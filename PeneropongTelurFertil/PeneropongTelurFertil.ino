// PeneropongTelurFertil — Peneropong telur fertil dengan LED + LDR + ESP32
// ---------------------------------------------------------------------------
// Telur fertil atau kosong, ketahuan tanpa memecahkannya. Alat ini
// menyinari telur dari bawah dengan LED putih terang (candling), lalu
// LDR di sisi seberang mengukur cahaya yang tembus. Telur yang berisi
// embrio menahan cahaya sehingga LDR gelap dan angka ADC rendah;
// telur kosong meneruskan cahaya sehingga LDR terang dan angka ADC
// tinggi. Hasilnya tampil di LCD: FERTIL atau KOSONG, plus buzzer
// dan LED indikator.
//
// Cara kerja: LED peneropong dinyalakan 3 detik saat tombol ukur
// ditekan. Setelah cahaya stabil, ESP32 membaca ADC 12-bit dari
// pembagi tegangan LDR (LDR ke 3V3, resistor 10k ohm ke GND),
// merata-rata 20 sampel, lalu membandingkan rata-rata dengan ambang.
// Di bawah ambang = FERTIL (cahaya tertahan embrio), di atas ambang
// = KOSONG (cahaya lolos). LED peneropong lalu dimatikan lagi.
//
// Kalibrasi ambang (lakukan sekali, di ruang gelap):
//   1. Ukur telur yang sudah pasti fertil, catat angka ADC di LCD.
//   2. Ukur telur yang sudah pasti kosong, catat angka ADC-nya.
//   3. Pasang AMBANG_FERTIL_ADC di tengah-tengah kedua angka itu.
//   Nilai awal 1200 cocok untuk LED putih terang 1W + LDR GL5528
//   pada telur ayam; telur yang lebih besar (bebek/angsa) atau LED
//   yang lebih redup butuh ambang berbeda.
//
// Peneropongan sebaiknya dilakukan hari ke-7 pengeraman: saat itu
// embrio sudah cukup besar untuk menahan cahaya, tapi telur kosong
// masih bening. Ukur SELALU di ruang gelap — cahaya ruangan yang
// bocor ke LDR membuat semua telur terbaca KOSONG.
//
// Wiring (lihat schematic.png):
//   LED putih terang 1W  anoda -> 5V, katoda -> resistor 100 ohm
//                          -> kolektor NPN 2N2222, emitor -> GND,
//                          basis -> resistor 1k ohm -> GPIO13
//   LDR GL5528           kaki 1 -> 3V3, kaki 2 -> node GPIO34,
//                          resistor 10k ohm dari node ke GND
//                          (pembagi tegangan 3V3 — JANGAN pakai 5V,
//                          ADC ESP32 hanya tahan 3,3 V)
//   LCD 16x2 I2C (0x27)  SDA -> GPIO21, SCL -> GPIO22, VCC -> 5V,
//                          GND -> GND
//   Buzzer aktif HIGH    +  -> GPIO25, - -> GND
//   LED hijau (FERTIL, seri resistor 220 ohm)   anoda -> GPIO32,
//                          katoda -> GND
//   LED merah (KOSONG, seri resistor 220 ohm)   anoda -> GPIO26,
//                          katoda -> GND
//   Tombol ukur (tanpa resistor luar, INPUT_PULLUP) -> GPIO27, GND
//   ESP32 dicatu USB 5V.
//
// Library yang dipakai:
//   LiquidCrystal_I2C 1.1.2 (lihat folder libraries/)
// ---------------------------------------------------------------------------

#include <LiquidCrystal_I2C.h>
#include <Wire.h>

// ------------------------- Konfigurasi -------------------------------------
// Pin sensor dan aktuator.
constexpr uint8_t PIN_LDR_ADC          = 34;  // node pembagi LDR (ADC1)
constexpr uint8_t PIN_LED_PENEROPONG   = 13;  // basis NPN 2N2222 (LED 1W)
constexpr uint8_t PIN_BUZZER           = 25;  // buzzer aktif HIGH
constexpr uint8_t PIN_LED_FERTIL       = 32;  // LED hijau (FERTIL), aktif HIGH
constexpr uint8_t PIN_LED_KOSONG       = 26;  // LED merah (KOSONG), aktif HIGH
constexpr uint8_t PIN_TOMBOL_UKUR      = 27;  // tombol aktif LOW (INPUT_PULLUP)

// Pin I2C LCD (pin default Wire ESP32).
constexpr uint8_t PIN_LCD_SDA = 21;
constexpr uint8_t PIN_LCD_SCL = 22;

// Alamat dan ukuran LCD.
constexpr uint8_t LCD_ALAMAT = 0x27;
constexpr uint8_t LCD_KOLOM  = 16;
constexpr uint8_t LCD_BARIS  = 2;

// ADC ESP32: resolusi 12 bit, referensi 3,3 V (3300 mV).
constexpr uint16_t ADC_MAKS            = 4095;
constexpr float    ADC_TEGANGAN_REF_MV = 3300.0f;

// Pembagi tegangan LDR: LDR ke 3V3, resistor 10k ohm ke GND.
// Tegangan node = 3,3 V x 10k / (R_LDR + 10k): makin terang LDR
// (hambatan turun) makin tinggi tegangan node dan angka ADC.
constexpr float    TEGANGAN_LDR_MV       = 3300.0f;   // catu pembagi (3V3)
constexpr float    RESISTOR_LDR_BAWAH_OHM = 10000.0f; // 10k ohm ke GND

// Ambang ukur: ADC di bawah ini = FERTIL, di atas ini = KOSONG.
// Kalibrasi sekali di ruang gelap (lihat header): ukur telur pasti
// fertil dan pasti kosong, pasang ambang di tengah-tengahnya.
constexpr uint16_t AMBANG_FERTIL_ADC = 1200;

// Sampling, durasi peneropong, dan debounce tombol.
constexpr uint8_t  JUMLAH_SAMPEL        = 20;    // sampel yang dirata-rata
constexpr uint8_t  JEDA_SAMPEL_MS       = 10;    // jeda antar sampel
constexpr uint32_t WAKTU_STABIL_MS      = 500;   // tunggu cahaya stabil
constexpr uint32_t DURASI_PENEROPONG_MS = 3000;  // LED menyala saat ukur
constexpr uint32_t DURASI_BIP_PENDEK_MS = 150;   // bunyi pendek (FERTIL)
constexpr uint32_t DURASI_BIP_PANJANG_MS = 600;  // bunyi panjang (KOSONG)
constexpr uint32_t DURASI_BUNYI_MS      = 600;   // total bunyi indikator
constexpr uint32_t DEBOUNCE_TOMBOL_MS   = 50;    // anti bouncing tombol
constexpr uint32_t BAUD_SERIAL          = 115200;

// ------------------------- Status telur ------------------------------------
enum StatusTelur : uint8_t {
  STATUS_BELUM_UKUR,
  STATUS_FERTIL,
  STATUS_KOSONG
};

// ------------------------- Objek global ------------------------------------
LiquidCrystal_I2C lcd(LCD_ALAMAT, LCD_KOLOM, LCD_BARIS);

bool     tombolTerakhir = HIGH;    // status tombol sebelumnya (INPUT_PULLUP)
uint32_t waktuTombolTerakhir = 0;  // millis() perubahan tombol terakhir

// ------------------------- Fungsi ------------------------------------------
// Baca rata-rata ADC dari node pembagi LDR (0-4095). Rata-rata dari
// beberapa sampel supaya angka di LCD tidak lompat-lompat.
uint16_t bacaAdcRataRata() {
  uint32_t jumlah = 0;
  for (uint8_t i = 0; i < JUMLAH_SAMPEL; i++) {
    jumlah += analogRead(PIN_LDR_ADC);
    delay(JEDA_SAMPEL_MS);
  }
  return static_cast<uint16_t>(jumlah / JUMLAH_SAMPEL);
}

// Hitung hambatan LDR (ohm) dari angka ADC, untuk Serial Monitor:
// Vnode = ADC/4095 x 3,3 V; R_LDR = 10k x (3,3 V - Vnode) / Vnode.
float hitungHambatanLdrOhm(uint16_t adc) {
  float teganganNodeMv = adc * ADC_TEGANGAN_REF_MV / ADC_MAKS;
  if (teganganNodeMv <= 0.0f || teganganNodeMv >= TEGANGAN_LDR_MV) {
    return -1.0f;  // di luar jangkauan ukur
  }
  return RESISTOR_LDR_BAWAH_OHM * (TEGANGAN_LDR_MV - teganganNodeMv)
         / teganganNodeMv;
}

// Tentukan status telur dari rata-rata ADC: di bawah ambang cahaya
// tertahan embrio (FERTIL), di atas ambang cahaya lolos (KOSONG).
StatusTelur tentukanStatus(uint16_t adcRataRata) {
  if (adcRataRata < AMBANG_FERTIL_ADC) {
    return STATUS_FERTIL;
  }
  return STATUS_KOSONG;
}

// Nama status untuk LCD dan Serial Monitor.
const char* namaStatus(StatusTelur status) {
  switch (status) {
    case STATUS_FERTIL: return "FERTIL";
    case STATUS_KOSONG: return "KOSONG";
    default:            return "-";
  }
}

// Tampilkan hasil ukur di LCD: baris 1 status, baris 2 angka ADC.
void tampilkanHasil(uint16_t adcRataRata, StatusTelur status) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(namaStatus(status));
  lcd.setCursor(0, 1);
  lcd.print("ADC ");
  lcd.print(adcRataRata);
}

// Atur buzzer dan LED indikator sesuai status. FERTIL: LED hijau +
// 2 bunyi pendek. KOSONG: LED merah + 1 bunyi panjang.
void aturIndikator(StatusTelur status) {
  digitalWrite(PIN_LED_FERTIL, status == STATUS_FERTIL ? HIGH : LOW);
  digitalWrite(PIN_LED_KOSONG, status == STATUS_KOSONG ? HIGH : LOW);
  if (status == STATUS_FERTIL) {
    for (uint8_t i = 0; i < 2; i++) {
      digitalWrite(PIN_BUZZER, HIGH);
      delay(DURASI_BIP_PENDEK_MS);
      digitalWrite(PIN_BUZZER, LOW);
      delay(DURASI_BIP_PENDEK_MS);
    }
  } else if (status == STATUS_KOSONG) {
    digitalWrite(PIN_BUZZER, HIGH);
    delay(DURASI_BIP_PANJANG_MS);
    digitalWrite(PIN_BUZZER, LOW);
  }
}

// Satu kali pengukuran penuh: nyalakan LED peneropong, tunggu cahaya
// stabil, baca ADC, tampilkan hasil + indikator selagi LED masih
// menyala, lalu matikan LED setelah total 3 detik.
void ukurTelur() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Meneropong...");
  digitalWrite(PIN_LED_PENEROPONG, HIGH);
  delay(WAKTU_STABIL_MS);

  uint16_t adcRataRata = bacaAdcRataRata();
  StatusTelur status = tentukanStatus(adcRataRata);
  tampilkanHasil(adcRataRata, status);
  aturIndikator(status);  // bunyi buzzer 600 ms, LED masih menyala

  float rLdrOhm = hitungHambatanLdrOhm(adcRataRata);
  Serial.print("ADC: ");
  Serial.print(adcRataRata);
  Serial.print(", R LDR: ");
  if (rLdrOhm > 0.0f) {
    Serial.print(rLdrOhm / 1000.0f, 1);
    Serial.print("k ohm");
  } else {
    Serial.print("di luar jangkauan");
  }
  Serial.print(", status: ");
  Serial.println(namaStatus(status));

  // LED tetap menyala sampai total 3 detik sejak dinyalakan,
  // supaya mata sempat melihat cahaya tembus di telur.
  delay(DURASI_PENEROPONG_MS - WAKTU_STABIL_MS
        - JUMLAH_SAMPEL * JEDA_SAMPEL_MS - DURASI_BUNYI_MS);
  digitalWrite(PIN_LED_PENEROPONG, LOW);
}

// Cek tombol ukur (aktif LOW, debounce): kalau ditekan, ukur telur.
void cekTombolUkur() {
  bool tombolSekarang = digitalRead(PIN_TOMBOL_UKUR);
  if (tombolSekarang != tombolTerakhir
      && millis() - waktuTombolTerakhir > DEBOUNCE_TOMBOL_MS) {
    waktuTombolTerakhir = millis();
    if (tombolSekarang == LOW) {
      ukurTelur();
    }
  }
  tombolTerakhir = tombolSekarang;
}

void setup() {
  Serial.begin(BAUD_SERIAL);
  pinMode(PIN_LED_PENEROPONG, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_FERTIL, OUTPUT);
  pinMode(PIN_LED_KOSONG, OUTPUT);
  pinMode(PIN_TOMBOL_UKUR, INPUT_PULLUP);
  digitalWrite(PIN_LED_PENEROPONG, LOW);
  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_LED_FERTIL, LOW);
  digitalWrite(PIN_LED_KOSONG, LOW);

  Wire.begin(PIN_LCD_SDA, PIN_LCD_SCL);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Peneropong Telur");
  lcd.setCursor(0, 1);
  lcd.print("Tekan tombol ukur");
  Serial.println("Peneropong telur fertil — LED + LDR + ESP32");
  Serial.println("Letakkan telur di antara LED dan LDR,");
  Serial.println("di ruang gelap, lalu tekan tombol ukur.");
}

void loop() {
  cekTombolUkur();
}
