# Peneropong Telur Fertil — ESP32 + LED + LDR + LCD I2C

Telur fertil atau kosong, kamu tahu tanpa memecahkannya. Alat kecil ini
menyinari telur dari bawah dengan LED putih terang (candling), lalu LDR di
sisi seberang mengukur cahaya yang tembus. Telur yang berisi embrio
menahan cahaya sehingga LDR gelap dan angka ADC rendah; telur kosong
meneruskan cahaya sehingga LDR terang dan angka ADC tinggi. Hasilnya
tampil di LCD 16x2 I2C: FERTIL atau KOSONG, plus buzzer dan LED indikator.

> 🎥 **Video demo (YouTube Shorts):** https://youtube.com/shorts/8dZ6FLe8GvI

## Cara kerja

LED putih terang 1W menyinari telur dari bawah selama 3 detik saat tombol
ukur ditekan. LDR GL5528 di sisi seberang telur membaca cahaya yang tembus
lewat pembagi tegangan 3V3 (LDR ke 3V3, resistor 10k ohm ke GND). ESP32
membaca tegangan node itu lewat ADC 12-bit, merata-rata 20 sampel, lalu
membandingkannya dengan ambang: di bawah ambang 1200 berarti cahaya
tertahan embrio (FERTIL), di atas ambang berarti cahaya lolos (KOSONG).

Peneropongan sebaiknya dilakukan hari ke-7 pengeraman: saat itu embrio
sudah cukup besar untuk menahan cahaya, tapi telur kosong masih bening.
Ukur SELALU di ruang gelap — cahaya ruangan yang bocor ke LDR membuat
semua telur terbaca KOSONG.

- **FERTIL** (ADC di bawah 1200) — LED hijau menyala + buzzer 2 bunyi pendek.
- **KOSONG** (ADC 1200 ke atas) — LED merah menyala + buzzer 1 bunyi panjang.

LED peneropong dicatu 5V lewat transistor NPN 2N2222 (basis GPIO13 via
resistor 1k ohm, kolektor via resistor 100 ohm ke katoda LED) — pin GPIO
ESP32 tidak boleh langsung menggerakkan LED 1W.

## Wiring

| Komponen | Pin modul | ESP32 / lain |
|---|---|---|
| LED putih terang 1W | anoda | 5V |
| LED putih terang 1W | katoda | Resistor 100 ohm → kolektor NPN 2N2222 |
| NPN 2N2222 | emitor | GND |
| NPN 2N2222 | basis | Resistor 1k ohm → GPIO13 |
| LDR GL5528 | kaki 1 | 3V3 |
| LDR GL5528 | kaki 2 | Node GPIO34, resistor 10k ohm dari node ke GND |
| LCD 16x2 I2C (0x27) | SDA | GPIO21 |
| LCD 16x2 I2C (0x27) | SCL | GPIO22 |
| LCD 16x2 I2C (0x27) | VCC | 5V |
| LCD 16x2 I2C (0x27) | GND | GND |
| Buzzer aktif HIGH | + | GPIO25 |
| Buzzer aktif HIGH | − | GND |
| LED hijau + resistor 220 Ω | anoda | GPIO32 |
| LED hijau | katoda | GND |
| LED merah + resistor 220 Ω | anoda | GPIO26 |
| LED merah | katoda | GND |
| Tombol ukur (INPUT_PULLUP) | kaki 1 | GPIO27 |
| Tombol ukur | kaki 2 | GND |
| ESP32 | USB | Adaptor USB 5V |

Skema lengkap: [`schematic.png`](schematic.png)

**PERHATIAN:** pembagi tegangan LDR memakai 3V3, BUKAN 5V — ADC ESP32
hanya tahan 3,3 V; kalau node LDR dicatu 5V, pin ADC bisa rusak.

## Konfigurasi

Semua pengaturan ada di bagian atas sketch
[`PeneropongTelurFertil/PeneropongTelurFertil.ino`](PeneropongTelurFertil/PeneropongTelurFertil.ino):

- `AMBANG_FERTIL_ADC = 1200` — ambang ukur (ADC di bawah ini = FERTIL)
- `JUMLAH_SAMPEL = 20`, `JEDA_SAMPEL_MS = 10` — rata-rata bacaan ADC
- `WAKTU_STABIL_MS = 500` — tunggu cahaya stabil sebelum baca ADC
- `DURASI_PENEROPONG_MS = 3000` — LED menyala 3 detik tiap pengukuran
- `RESISTOR_LDR_BAWAH_OHM = 10000` — resistor 10k ohm pembagi LDR

## Kalibrasi ambang

Lakukan sekali, di ruang gelap:

1. Ukur telur yang sudah pasti fertil, catat angka ADC di LCD.
2. Ukur telur yang sudah pasti kosong, catat angka ADC-nya.
3. Pasang `AMBANG_FERTIL_ADC` di tengah-tengah kedua angka itu.

Nilai awal 1200 cocok untuk LED putih terang 1W + LDR GL5528 pada telur
ayam; telur yang lebih besar (bebek/angsa) atau LED yang lebih redup
butuh ambang berbeda. Hambatan LDR juga tampil di Serial Monitor
(115200 baud) untuk membantu kalibrasi.

## Verifikasi compile

Sketch terverifikasi compile dengan Arduino CLI 1.6.0, ESP32 core 4.0.0:

- Sketch memakai **322.829 byte (24%)** dari program storage
- Variabel global memakai **24.704 byte (7%)** dari dynamic memory
- Library: LiquidCrystal_I2C 1.1.2 (lihat folder `libraries/`)

## Library yang dipakai

- LiquidCrystal_I2C 1.1.2 — lihat `libraries/LiquidCrystal_I2C.zip`
