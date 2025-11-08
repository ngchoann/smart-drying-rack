#include <EEPROM.h>              // Thư viện EEPROM – lưu trạng thái phơi/thu khi mất điện
#include <IRremote.h>            // Thư viện nhận tín hiệu remote hồng ngoại
#include <DHT.h>                 // Thư viện cảm biến nhiệt độ/độ ẩm DHT11
#include <LiquidCrystal_I2C.h>   // Thư viện LCD I2C 16x2
#include <Wire.h>                // Thư viện giao tiếp I2C

// --- HẰNG SỐ CẤU HÌNH ---
const int HUMIDITY_THRESHOLD = 80;     // Ngưỡng độ ẩm 80%: trên mức này sẽ thu vào
const int LIGHT_THRESHOLD = 500;       // Ngưỡng ánh sáng: nhỏ hơn 500 => trời sáng

// --- KHAI BÁO CHÂN ---
const int rainPin = 7;                 // Cảm biến mưa (digital)
const int extendButtonPin = 11;        // Nút nhấn phơi ra
const int retractButtonPin = 10;       // Nút nhấn thu vào
const int irPin = 9;                   // Chân nhận tín hiệu hồng ngoại
const int ldrPin = A0;                 // Cảm biến LDR (analog)
const int dhtPin = 8;                  // Cảm biến DHT11
const int IN1 = 5;                     // Chân điều khiển mô-tơ chiều 1
const int IN2 = 4;                     // Chân điều khiển mô-tơ chiều 2
const int ENA = 3;                     // Chân Enable mô-tơ (PWM) — đổi từ 1 sang 3

// --- MÃ REMOTE ---
const uint32_t EXTEND_CODE = 4127850240;   // Mã IR cho lệnh phơi ra
const uint32_t RETRACT_CODE = 4161273600;  // Mã IR cho lệnh thu vào

// --- KHỞI TẠO ĐỐI TƯỢNG ---
DHT dht(dhtPin, DHT11);                // Tạo đối tượng cảm biến DHT11
LiquidCrystal_I2C lcd(0x27, 16, 2);    // Tạo LCD địa chỉ 0x27, 16 ký tự x 2 dòng

// --- BIẾN TRẠNG THÁI ---
bool extended = false;                 // Đang phơi ra?
bool retracted = true;                 // Đang thu vào?
float temperature = 0.0;               // Nhiệt độ đọc được
float humidity = 0.0;                  // Độ ẩm đọc được
bool isBright = false;                 // Trạng thái sáng/tối

// --- ĐỊA CHỈ LƯU EEPROM ---
const int EEPROM_ADDRESS = 0;          // Lưu 1 byte tại ô nhớ 0

void setup() {
  pinMode(rainPin, INPUT);             // Cảm biến mưa
  pinMode(extendButtonPin, INPUT_PULLUP); // Nút nhấn phơi (kéo lên, LOW khi nhấn)
  pinMode(retractButtonPin, INPUT_PULLUP); // Nút nhấn thu
  pinMode(ldrPin, INPUT);              // LDR đọc sáng tối
  pinMode(IN1, OUTPUT);                // Chân điều khiển mô-tơ
  pinMode(IN2, OUTPUT);                // Chân điều khiển mô-tơ
  pinMode(ENA, OUTPUT);                // Enable mô-tơ
  digitalWrite(ENA, HIGH);             // Bật mô-tơ

  IrReceiver.begin(irPin, true, 13);   // Khởi động IR ở chân 9, LED báo chân 13
  Serial.begin(9600);                  // Giao tiếp Serial
  dht.begin();                         // Khởi động cảm biến DHT11
  lcd.init();                          // Khởi động LCD
  lcd.backlight();                     // Bật đèn nền LCD

  byte state = EEPROM.read(EEPROM_ADDRESS); // Đọc trạng thái lưu trước đó
  extended = (state == 1);             // 1 = đang phơi
  retracted = !extended;               // Trạng thái ngược lại

  Serial.println(F("He thong san sang!"));   // Thông báo Serial
  Serial.print(F("Trang thai ban dau: "));
  Serial.println(extended ? F("Extended") : F("Retracted"));

  lcd.setCursor(0, 0);                 // Hiển thị chào
  lcd.print(F("Gian Phoi Thong"));
  lcd.setCursor(0, 1);
  lcd.print(F("Minh San Sang..."));
  delay(1500);                         // Tạm dừng hiển thị 1.5s
}

void loop() {
  delay(2000);                         // DHT cần 2s mỗi lần đọc

  bool isRaining = digitalRead(rainPin) == LOW; // LOW = có mưa
  int lightValue = analogRead(ldrPin); // Đọc giá trị ánh sáng (0–1023)
  isBright = (lightValue < LIGHT_THRESHOLD);    // <500 => sáng

  temperature = dht.readTemperature(); // Đọc nhiệt độ (°C)
  humidity = dht.readHumidity();       // Đọc độ ẩm (%)

  if (isnan(temperature) || isnan(humidity)) {  // Nếu lỗi cảm biến
    Serial.println(F("Loi doc cam bien DHT11!"));
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("!!! LOI CAM BIEN !!!"));
    lcd.setCursor(0, 1);
    lcd.print(F(" KIEM TRA DHT11 "));
    return;                            // Thoát vòng lặp
  }

  updateLCD();                         // Cập nhật LCD hiển thị dữ liệu

  // --- TỰ ĐỘNG ---
  if ((!isBright || isRaining || humidity > HUMIDITY_THRESHOLD) && extended) {
    retract();                         // Nếu tối, mưa, ẩm cao và đang phơi -> thu vào
    return;
  }

  if (isBright && !isRaining && humidity <= HUMIDITY_THRESHOLD && !extended) {
    extend();                          // Nếu sáng, khô ráo, ẩm thấp và đang thu -> phơi ra
    return;
  }

  // --- ĐIỀU KHIỂN BẰNG NÚT ---
  if (isBright && !isRaining) {        // Chỉ hoạt động khi trời sáng và không mưa
    static bool lastExtendButton = HIGH;           // Trạng thái nút cũ
    bool currentExtendButton = digitalRead(extendButtonPin); // Trạng thái nút hiện tại
    if (currentExtendButton == LOW && lastExtendButton == HIGH) {
      delay(50);                       // Chống dội phím
      if (digitalRead(extendButtonPin) == LOW && !extended) {
        extend();                      // Phơi ra
        return;
      }
    }
    lastExtendButton = currentExtendButton;

    static bool lastRetractButton = HIGH;
    bool currentRetractButton = digitalRead(retractButtonPin);
    if (currentRetractButton == LOW && lastRetractButton == HIGH) {
      delay(50);
      if (digitalRead(retractButtonPin) == LOW && extended) {
        retract();                     // Thu vào
        return;
      }
    }
    lastRetractButton = currentRetractButton;
  }

  // --- ĐIỀU KHIỂN BẰNG REMOTE ---
  if (IrReceiver.decode()) {           // Nếu nhận tín hiệu IR
    uint32_t dataRemote = IrReceiver.decodedIRData.decodedRawData;
    Serial.print(F("Tin hieu IR: "));
    Serial.println(dataRemote, HEX);   // In mã HEX ra Serial

    if (dataRemote == EXTEND_CODE && !extended && isBright && !isRaining) {
      extend();                        // Lệnh phơi (chỉ khi an toàn)
    } else if (dataRemote == RETRACT_CODE && extended) {
      retract();                       // Lệnh thu (luôn được phép)
    }
    IrReceiver.resume();               // Chuẩn bị nhận tín hiệu tiếp theo
  }
}

// --- HÀM PHƠI RA ---
void extend() {
  if (!extended) {
    Serial.println(F("Phoi ra..."));
    digitalWrite(IN1, HIGH);           // Mô-tơ quay thuận
    digitalWrite(IN2, LOW);
    delay(2000);                       // Chạy 2 giây
    digitalWrite(IN1, LOW);            // Dừng mô-tơ
    digitalWrite(IN2, LOW);

    extended = true;                   // Cập nhật trạng thái
    retracted = false;
    EEPROM.update(EEPROM_ADDRESS, 1);  // Ghi 1 = phơi ra
    updateLCD();                       // Cập nhật LCD
  }
}

// --- HÀM THU VÀO ---
void retract() {
  if (!retracted) {
    Serial.println(F("Thu vao..."));
    digitalWrite(IN1, LOW);            // Mô-tơ quay ngược
    digitalWrite(IN2, HIGH);
    delay(2000);                       // Chạy 2 giây
    digitalWrite(IN1, LOW);            // Dừng mô-tơ
    digitalWrite(IN2, LOW);

    retracted = true;                  // Cập nhật trạng thái
    extended = false;
    EEPROM.update(EEPROM_ADDRESS, 0);  // Ghi 0 = thu vào (đã sửa lỗi)
    updateLCD();                       // Cập nhật LCD
  }
}

// --- HÀM CẬP NHẬT LCD ---
void updateLCD() {
  lcd.clear();                         // Xóa màn hình
  lcd.setCursor(0, 0);
  lcd.print(F("T:"));
  lcd.print(temperature, 1);           // In nhiệt độ
  lcd.write(223);                      // Ký hiệu độ °
  lcd.print(F("C H:"));
  lcd.print(humidity, 1);              // In độ ẩm
  lcd.print(F("%"));

  lcd.setCursor(0, 1);
  lcd.print(digitalRead(rainPin) == LOW ? F("Mua|") : F("Kho|")); // Trạng thái mưa
  lcd.print(isBright ? F("Sang|") : F("Toi|"));                  // Trạng thái sáng/tối
  lcd.print(extended ? F("PHOI") : F("THUVAO"));                 // Trạng thái giàn phơi
}
