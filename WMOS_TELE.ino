#include <ESP8266WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <WiFiManager.h> // Pustaka untuk pengaturan WiFi via web portal
#include <NTPClient.h>
#include <WiFiUdp.h>
#include <EEPROM.h>      // Pustaka untuk menyimpan jadwal secara permanen

// Token dari BotFather
#define BOTtoken "8288677210:AAE2_GyR0a0api2hz8-2W7j_bzlCYVhvbLg"

// Chat ID kamu (bisa didapat dari @userinfobot)
#define CHAT_ID "8609936066"

// Konfigurasi NTP untuk Waktu Indonesia (WIB = UTC+7 -> 7 * 3600 = 25200 detik)
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", 25200, 60000);

WiFiClientSecure client;
UniversalTelegramBot bot(BOTtoken, client);

const int relayPin = D1; // Pin relay
bool relayState = false;
bool confirmReset = false; // Status untuk konfirmasi reset 2x

// Variabel Penjadwalan Waktu (Default awal jika belum ada data tersimpan)
int startHour = 18;
int startMinute = 0;
int endHour = 22;
int endMinute = 0;
bool scheduleEnabled = true; // Status aktif/nonaktif penjadwalan otomatis

// Fungsi memuat jadwal dari EEPROM
void loadScheduleFromEEPROM() {
  EEPROM.begin(512);
  byte sh = EEPROM.read(100);
  byte sm = EEPROM.read(101);
  byte eh = EEPROM.read(102);
  byte em = EEPROM.read(103);
  EEPROM.end();

  // Validasi nilai jam (0-23) dan menit (0-59)
  if (sh <= 23 && sh != 255) startHour = sh;
  if (sm <= 59 && sm != 255) startMinute = sm;
  if (eh <= 23 && eh != 255) endHour = eh;
  if (em <= 59 && em != 255) endMinute = em;
}

// Fungsi menyimpan jadwal ke EEPROM
void saveScheduleToEEPROM() {
  EEPROM.begin(512);
  EEPROM.write(100, startHour);
  EEPROM.write(101, startMinute);
  EEPROM.write(102, endHour);
  EEPROM.write(103, endMinute);
  EEPROM.commit();
  EEPROM.end();
}

void setup() {
  Serial.begin(115200);

  pinMode(relayPin, OUTPUT);
  digitalWrite(relayPin, HIGH); // Memastikan relay mati (OFF) pada awal startup
  relayState = false;

  // Muat jadwal tersimpan dari EEPROM
  loadScheduleFromEEPROM();

  // Inisialisasi WiFiManager
  WiFiManager wifiManager;

  // Hapus baris komentar di bawah ini (hilangkan tanda //) HANYA JIKA Anda ingin 
  // mereset/menghapus memori WiFi yang tersimpan sebelumnya.
  // wifiManager.resetSettings();

  // Mencoba terhubung ke WiFi terakhir secara cepat.
  // Jika gagal, ESP8266 akan memancarkan Access Point dengan nama "ESP8266_Config"
  Serial.println("Mencoba menghubungkan ke WiFi...");
  
  if (!wifiManager.autoConnect("ESP8266_Config")) {
    Serial.println("Gagal terhubung dan waktu habis (timeout). Merestart perangkat...");
    delay(3000);
    ESP.restart();
    delay(5000);
  }

  // Jika berhasil terhubung
  Serial.println("\nWiFi Berhasil Terhubung!");
  Serial.print("Alamat IP: ");
  Serial.println(WiFi.localIP());
  
  client.setInsecure(); // untuk HTTPS Telegram

  // Mulai sinkronisasi waktu NTP
  timeClient.begin();
  timeClient.update();

  // Kirim notifikasi ke Telegram saat berhasil terhubung
  String pesanNotifikasi = "✅ ESP8266 Berhasil Terhubung ke WiFi!\n🌐 Alamat IP: " + WiFi.localIP().toString() + 
                           "\n⏰ Jadwal Aktif: " + String(startHour) + ":" + (startMinute < 10 ? "0" : "") + String(startMinute) + 
                           " s.d " + String(endHour) + ":" + (endMinute < 10 ? "0" : "") + String(endMinute);
  bot.sendMessage(CHAT_ID, pesanNotifikasi, "");
}

unsigned long lastTimeCheck = 0;

void loop() {
  // Update waktu NTP setiap 60 detik untuk pengecekan jadwal otomatis
  if (millis() - lastTimeCheck > 60000 || lastTimeCheck == 0) {
    timeClient.update();
    lastTimeCheck = millis();

    if (scheduleEnabled) {
      int currentH = timeClient.getHours();
      int currentM = timeClient.getMinutes();
      
      int currentTimeInMinutes = currentH * 60 + currentM;
      int startTimeInMinutes = startHour * 60 + startMinute;
      int endTimeInMinutes = endHour * 60 + endMinute;

      bool shouldBeOn = false;
      if (startTimeInMinutes <= endTimeInMinutes) {
        shouldBeOn = (currentTimeInMinutes >= startTimeInMinutes && currentTimeInMinutes < endTimeInMinutes);
      } else {
        // Rentang melintasi tengah malam
        shouldBeOn = (currentTimeInMinutes >= startTimeInMinutes || currentTimeInMinutes < endTimeInMinutes);
      }

      if (shouldBeOn && !relayState) {
        digitalWrite(relayPin, HIGH); 
        relayState = true;
      } else if (!shouldBeOn && relayState) {
        digitalWrite(relayPin, LOW);
        relayState = false;
      }
    }
  }

  int numNewMessages = bot.getUpdates(bot.last_message_received + 1);

  while (numNewMessages) {
    for (int i = 0; i < numNewMessages; i++) {
      String text = bot.messages[i].text;
      String chat_id = bot.messages[i].chat_id;

      if (chat_id != CHAT_ID) {
        bot.sendMessage(chat_id, "Unauthorized user", "");
        continue;
      }

      if (text == "/start") {
        String welcome = "Kontrol Relay & Jadwal\n";
        welcome += "/on - Nyalakan relay manual\n";
        welcome += "/off - Matikan relay manual\n";
        welcome += "/schedule HH:MM HH:MM - Set jam (Contoh: /schedule 06:00 17:30)\n";
        welcome += "/status - Cek status & jadwal\n";
        welcome += "/reset - Reset pengaturan WiFi (Butuh 2x konfirmasi)\n";  
        bot.sendMessage(chat_id, welcome, "");
        confirmReset = false; // Batalkan status konfirmasi jika kembali ke menu /start
      }

      if (text == "/on") {
        scheduleEnabled = false; // Nonaktifkan otomatis sementara jika dikontrol manual
        digitalWrite(relayPin, HIGH); // aktif (tergantung modul relay)
        relayState = true;
        bot.sendMessage(chat_id, "Relay ON (Manual Mode)", "");
        confirmReset = false;
      }

      if (text == "/off") {
        scheduleEnabled = false;
        digitalWrite(relayPin, LOW);
        relayState = false;
        bot.sendMessage(chat_id, "Relay OFF (Manual Mode)", "");
        confirmReset = false;
      }

      // Perintah untuk mengatur jadwal: /schedule 08:00 17:00
      if (text.startsWith("/schedule ")) {
        if (text.length() >= 16) {
          startHour = text.substring(10, 12).toInt();
          startMinute = text.substring(13, 15).toInt();
          endHour = text.substring(16, 18).toInt();
          endMinute = text.substring(19, 21).toInt();
          
          // Simpan jadwal baru secara permanen ke EEPROM
          saveScheduleToEEPROM();
          
          scheduleEnabled = true; // Aktifkan kembali mode otomatis

          String rep = "✅ Jadwal Berhasil Diperbarui & Disimpan!\n";
          rep += "Nyala: " + String(startHour) + ":" + (startMinute < 10 ? "0" : "") + String(startMinute) + "\n";
          rep += "Mati: " + String(endHour) + ":" + (endMinute < 10 ? "0" : "") + String(endMinute) + "\n";
          rep += "Mode Otomatis diaktifkan kembali.";
          bot.sendMessage(chat_id, rep, "");
        } else {
          bot.sendMessage(chat_id, "Format salah. Gunakan: /schedule 06:00 18:00", "");
        }
        confirmReset = false;
      }

      if (text == "/status") {
        String stat = "📊 Status Sistem:\n";
        stat += "Relay: " + String(relayState ? "ON" : "OFF") + "\n";
        stat += "Mode Jadwal: " + String(scheduleEnabled ? "Aktif (Otomatis)" : "Manual") + "\n";
        stat += "Jam Nyala: " + String(startHour) + ":" + (startMinute < 10 ? "0" : "") + String(startMinute) + "\n";
        stat += "Jam Mati: " + String(endHour) + ":" + (endMinute < 10 ? "0" : "") + String(endMinute) + "\n";
        stat += "Jam Sekarang: " + timeClient.getFormattedTime();
        bot.sendMessage(chat_id, stat, "");
        confirmReset = false;
      }

      // Perintah untuk mereset pengaturan WiFi via Telegram dengan konfirmasi 2x
      if (text == "/reset") {
        if (!confirmReset) {
          // Jika baru 1x kirim, minta konfirmasi kedua
          confirmReset = true;
          bot.sendMessage(chat_id, "⚠️ *Konfirmasi Reset WiFi*\nKirim perintah `/reset` sekali lagi untuk mengonfirmasi penghapusan memori WiFi.", "Markdown");
        } else {
          // Jika sudah 2x kirim berturut-turut, jalankan proses reset
          bot.sendMessage(chat_id, "🔄 Mengatur ulang pengaturan WiFi...\nESP8266 akan merestart dan memancarkan WiFi konfigurasi kembali.", "");
          delay(1000);
          WiFiManager wifiManager;
          wifiManager.resetSettings(); 
          ESP.restart();          
        }
      }
    }

    numNewMessages = bot.getUpdates(bot.last_message_received + 1);
  }

  delay(1000);
}