# Değişiklik Günlüğü

## 2.1.1 — 2026-12-02

Güvenlik düzeltmeleri; yeni özellik yok.

### Güvenlik
- **IPC artık `/tmp`'ye düşmez (davranış değişikliği):** `XDG_RUNTIME_DIR`
  tanımlı değilken soket eskiden ortak geçici klasöre
  (`/tmp/uykusuz-UID.sock`) açılıyordu; orada adı başka bir kullanıcı önce
  alabilirdi. Artık yalnız `/run/user/UID` kullanılır, o da kullanıcının
  kendi klasörüyse ve izni 0700 ise. Değilse IPC kapalıdır: GUI açılışta
  bunu söyler, `toggle`/`stop`/`start` nedenini yazıp 1 ile çıkar, ikinci
  açılış ikinci bir pencere açar. `XDG_RUNTIME_DIR` olmayan oturumlarda
  (bazı `su`/`sudo -u`/cron ortamları) bu fark edilir. `XDG_RUNTIME_DIR`
  tanımlı ama göreli ya da kullanıcıya ait 0700 bir klasör değilse de yok
  sayılır ve aynı kural uygulanır.
- **İstemci yalnız kendi soketine bağlanır:** yoldaki dosya bu kullanıcıya
  ait bir soket olmalıdır (sembolik bağ ve sıradan dosya reddedilir) ve
  karşı uç aynı kullanıcı olmalıdır (`SO_PEERCRED`).
- **Terminal çıktısı:** dışarıdan gelen metinden (logind'deki engel sahibi,
  yollar, komut satırı) C0'a ek olarak C1 kontrol karakterleri
  (U+0080–U+009F) ve metni yeniden sıralayan bidi kontrolleri
  (U+202A–U+202E, U+2066–U+2069, U+200E, U+200F, U+061C) de silinir.
  `status --json` çıktısında aynı karakterler silinmez, `\uXXXX` kaçışı
  olarak yazılır: JSON geçerli kalır, değer değişmez.

### Düzeltmeler
- **AppImage lisans metinleri eksiksiz:** paketlenen kitaplıkların telif
  dosyalarının `/usr/share/common-licenses/` altında andığı her metin
  (GPL-2, LGPL-2.1, MPL-1.1, Apache-2.0 vb.) artık
  `usr/share/doc/uykusuz/` altında aynı adla gelir; eksik metin derlemeyi
  durdurur.

## 2.1.0 — 2026-12-02

Kurulum sürümü: Uykusuz tek dosyalık bir AppImage olarak gelir, kendini
`uykusuz install` ile kurar ve `uykusuz uninstall` ile iz bırakmadan kaldırır.
Ayarlar iki TOML dosyasına ayrıldı.

### Kırıcı değişiklikler
- **Eski ayarlar taşınmaz:** 2.0'ın `~/.config/kaktusdev/Uykusuz.conf`
  dosyası ilk GUI açılışında silinir; dil ve son kullanılan değerler bir kez
  varsayılana döner, güncelleme denetimi tercihi de kapalıya döner.
- **CMake `install()` kuralları kaldırıldı:** kaynaktan derleyenler
  `cmake --install` yerine derlenen programla `uykusuz install` çalıştırır.

### Yeni
- **AppImage:** `uykusuz-2.1.0-linux-x86_64.AppImage`, tek dosya, yalnız
  x86_64. Kubuntu 26.04'te derlendi; glibc 2.43 ya da daha yenisi gerekir.
  Qt 6 kitaplıkları GNU LGPLv3 ile ayrı `.so` dosyaları olarak gelir:
  değiştirilmemiş Ubuntu kaynaklarından derlenmişlerdir; linuxdeploy
  sembollerini ayıklar ve RUNPATH ayarlar. Lisans metinleri, telif dosyaları
  ve kaynak kodu teklifi
  `usr/share/doc/uykusuz/` altındadır. Hakkında sekmesinde "Qt: LGPLv3"
  bağlantısı var.
- **`uykusuz install`:** programı (AppImage'dan çalışıyorsa AppImage
  dosyasının kendisini) `~/.local/bin/uykusuz`'a kopyalar; menü girdisi,
  ikon, metainfo, man sayfası, bash/zsh tamamlamaları ve künye kaydını yazar.
  Tekrar çalıştırmak günceller. `$APPIMAGE` yalnızca program kendi
  `$APPDIR`'i içinden çalışıyorsa dikkate alınır; başka bir AppImage'ın
  içinden açılan terminalden yanlış dosya kopyalanmaz.
- **`uykusuz uninstall [--yes|--keep-data] [--dry-run]`:** çalışan GUI'yi
  kapatır, kurulumun yazdığı her şeyi siler, ayarların da silinip
  silinmeyeceğini sorar (Enter = evet), sonra yeniden denetler; geride bir
  şey kaldıysa sıfırdan farklı kodla çıkar. `--dry-run` hiçbir şeyi
  değiştirmeden listeler. Aynısı GUI'de Ayarlar → **Kaldır…** butonunda.
- `install` ve `uninstall` fazla argümanı reddeder (çıkış kodu 2):
  `uykusuz uninstall dry-run` gibi bir yazım hatası gerçek kaldırma yapmaz.
- **`uykusuz paths`:** Uykusuz'un oluşturduğu her dosya ve klasörü, kimin
  oluşturduğunu ve şu an var olup olmadığını listeler.
- **Pil yüzde eşiği geri geldi** (2.0.0'da kaldırılmıştı): GUI'de "% altına
  düşünce bırak"; pil N ve üstündeyken tutar, N'nin altına düşünce bırakır,
  0 = kapalı. Yalnızca GUI'de; CLI pile geçişte bırakmaya devam eder.
- **Prize takılınca kaldığı yerden devam geri geldi** (2.0.0'da
  kaldırılmıştı): GUI'de "Prize takılınca kaldığı yerden devam et" kutusu,
  CLI'de `--battery-resume`. Pilde oturum duraklatılır ve **Bekliyor**
  durumuna geçer (pencere, tepsi, durum kapsülü); AC 5 sn kesintisiz
  dönünce devam eder. **Durdur** bekleyen devamı iptal eder. Bitiş anı duvar
  saatinde sabittir; süre pilde dolarsa yıkıcı eylem çalıştırılmaz. Eşikle
  birlikte: pil N'nin altına düşünce duraklatır. IPC `STATUS` yeniden
  `PAUSED n` yanıtını, `status --json` yeniden `paused` alanını verir.
  Tercih `state.toml`'da `battery_resume` olarak saklanır.
- **IPC `QUIT` komutu:** çalışan GUI düzgün kapanır (durum kaydedilir).

### Değişiklikler
- **Ayarlar:** tercihler (`lang`, `update.check` = `off`/`auto`, varsayılan
  `off`) `~/.config/kaktusdev/uykusuz/config.toml`'da, son kullanılan
  değerler `~/.local/state/kaktusdev/uykusuz/state.toml`'da. Dosyalar atomik,
  0600 izinle ve yalnızca içerik değişince yazılır; ayrıştırılamayan
  `config.toml` bildirilir ve üzerine yazılmaz, bilinmeyen anahtarlar
  bildirilip korunur.
- **Autostart** artık kurulu programı (`~/.local/bin/uykusuz`) başlatır;
  çalışan dosyayı (indirme klasöründeki AppImage ya da geliştirme derlemesi)
  değil. Bu yüzden autostart artık kurulum gerektirir: program kurulu
  değilken kutu işaretlenirse giriş yazılmaz, çalışan dosyanın tam yoluyla
  (`<dosya> install`) kurulum yapılması gerektiği bildirilir ve kutu
  boşaltılır.
- **IPC soketi** `$XDG_RUNTIME_DIR/uykusuz.sock` oldu (eskiden
  `uykusuz-UID.sock`).

## 2.0.0 — 2026-12-01

Sadeleştirme sürümü: kullanılmayan özellikler kod, CLI, IPC, ayar, çeviri,
test ve belgeleriyle birlikte tamamen kaldırıldı. Takma ad ya da uyumluluk
yolu yoktur; kaldırılan özelliklerin eski ayar anahtarları yok sayılır.
Yayınlanmamış 1.6.4'ün değişiklikleri bu sürüme katıldı.

### Kırıcı değişiklikler
- **Kapağı kapatmak artık engellenmiyor:** logind engeli yalnızca `sleep`
  (ekran seçeneğiyle `sleep:idle`) alır; `handle-lid-switch` hiçbir durumda
  istenmez. Uykusuz aktifken kapak kapanınca masaüstünün/logind'in kapak
  ayarı (`HandleLidSwitch`) uygulanır — varsayılan ayarda makine uyur.
  Kapak kapalıyken uyanık kalmak için:
  `systemd-inhibit --what=handle-lid-switch uykusuz run ...`
- **`--battery-resume` kaldırıldı:** yerine `--battery-stop` kullanın (pile
  geçince bırakır; prize takılınca kendiliğinden devam yoktur). GUI'deki
  "prize takılınca kaldığı yerden devam" kutusu da kaldırıldı.
- **"Bekliyor" (Paused) durumu kaldırıldı:** GUI, tepsi ve durum kapsülünde
  yok; `status --json` çıktısında `paused` alanı yok; IPC `STATUS` yanıtı
  yalnızca `ACTIVE n` ya da `IDLE`.
- **Dış dil paketi klasörleri ve Diller penceresi kaldırıldı:**
  `~/.config/uykusuz/lang`, `$XDG_DATA_DIRS/uykusuz/lang` ve `<bindir>/lang`
  okunmaz, depodan dil indirilmez. Macarca (`hu`) artık gömülü; `tr`, `en`
  ve `hu` dışındaki `--lang` kodu uyarıyla İngilizce'ye düşer.
- **Pil yüzde eşiği ("% altına düşünce bırak") kaldırıldı.**
- **Masaüstü ayar butonları kaldırıldı:** KDE güç/kilit/kısayol ve GNOME güç
  butonları. Kısayol elle bağlanır (README → Global kısayol).

### Düzeltmeler
- **Başarısız başlatmada ekran engeli sızıyordu:** uyku engeli kurulamasa da
  ekran engeli alınıyor, oturum aktif olmadığı için hiç bırakılmıyordu (çerez
  sonraki başlatmada üzerine yazılıyordu). Artık başarısız `acquire` hiçbir
  engel bırakmaz.
- **Sistem sekmesi ilk açılışta "logind yok" gösteriyordu:** ilk async
  `ListInhibitors` yanıtı gelene kadar nötr `—` gösterilir.
- **Süre sonu uyarısı görünürken dil değişince** iptal butonu genel etikete
  dönüyordu; artık uyarıdaki metni korur.
- **Autostart dosyası atomik yazılır** (`QSaveFile`); `GenericConfigLocation`
  boşsa `~/.config` kullanılır.

### İç temizlik
- Hiç çalışmayan "backend yok" yolları (Windows TODO dalı, boş backend
  denetimleri ve metinleri) silindi; controller boş olmayan bir backend
  ister. Çıkış kodu 1 açıklamasında "backend yok" artık yok.
- `UYKUSUZ_LANG_URL` CMake ayarı ve `lang/index.json` kaldırıldı;
  `tools/check_lang.py` yalnız gömülü dilleri (hu dahil) eksiksiz olarak
  denetler, `--check-index` yok.

### Belgeler
- CLI yardımındaki çıkış kodları (en, tr, hu) man sayfası ve README ile
  aynı: engel/süre sonu eylemi hataları ve `128+n` eklendi.
- man: portal yalnızca ScreenSaver'dan sonra ekran yedeğidir; FILES'a
  autostart dosyası ve IPC soketinin `/tmp` yedeği eklendi.

## 1.6.3 — 2026-10-10

1.6.2'nin üçüncü tur incelemesi. Dışa dönük sözleşmeler ve Qt 6.4 tabanı
değişmedi.

### Düzeltmeler
- **Terminaldeki Ctrl+C sarılan komuta iki kez ulaşıyordu (1.6.2 gerilemesi):**
  1.6.2 `kill -INT <uykusuz>` sorununu ilk sinyali her durumda komuta ileterek
  çözdü; ama terminalde Ctrl+C'yi çekirdek zaten tüm ön plan grubuna, yani
  komuta da yollar — uykusuz bir kopya daha gönderiyordu. Gerçek pty ile
  ölçüldü: 1.6.2'de 3 denemenin 2-3'ünde komut SIGINT'i iki kez aldı. Birçok
  araç (npm, docker compose, cargo …) ikinci Ctrl+C'yi "zorla kapat" sayar:
  düzgün kapanması gereken iş yarıda kesilebiliyordu; ayrıca her Ctrl+C'de
  yanıltıcı "sinyal iletildi" basılıyordu. Artık işleyici `SA_SIGINFO` ile
  sinyalin kaynağını (`si_code`) self-pipe'tan geçirir: bir süreç gönderdiyse
  (`kill`/`sigqueue`, `si_code <= 0`) iletilir ve bildirilir; çekirdek
  ürettiyse (terminal Ctrl+C, `SI_KERNEL`) yalnızca beklenir. İkinci sinyal
  her iki kaynakta da komutu zorla bitirir (137).
- **Başarısız bildirimin arkasındaki bildirim kayboluyordu:** ilk Notify
  başarısız olunca, yanıt beklenirken aynı etiketle kuyruğa giren bildirim
  tepsi yedeğine düşmüyordu.

### Testler
- `tests/cli_contract.sh` gerçek pty üzerinden Ctrl+C basar: komuta tam bir
  kez ulaşmalı (üç deneme) ve onu yok sayan komutu ikinci Ctrl+C bitirmeli;
  `kill -INT` iletimi testi korunur. 20 kontrol; birim test fonksiyonu 107 → 110.
- `Notifier` testleri (başarısızlıkta yedek, kuyruktaki bildirimin yedeği,
  yanıttan önce kapatılan bildirim): var olmayan bir servis adı ve sanal
  `fallback` dikişiyle — bildirim sunucusu taklit edilmez. Test ikilisi artık
  `Qt6::Widgets`'a bağlanır (QSystemTrayIcon; pencere açılmaz).

## 1.6.2 — 2026-10-10

1.6.1'in bağımsız incelemesi: Qt 6.4 (Ubuntu 24.04) üzerinde derleme + test,
ASan/UBSan, clang-tidy ve sahte logind/UPower/Notifications servisleriyle
canlı GUI/CLI doğrulaması. 1.6.1'in "doğrulanamayanlar" listesindeki iki madde
(Qt 6.4 derlemesi, D-Bus servisi yokken davranış) kapatıldı; birinde gerçek
hata çıktı.

### Düzeltmeler
- **Qt 6.4'te async D-Bus geri çağrıları hiç gelmiyordu (yüksek):** veri yolu
  bağlı değilse `asyncCall()` "bitmiş+hatalı" çağrı döndürür ve 6.4'te
  `QDBusPendingCallWatcher::finished` YAYINLANMAZ (6.10'da yayınlanıyor —
  1.6.1 orada geliştirildi). System bus olmayan ortamda (container, chroot,
  nadir dağıtım) GUI'de pil kutuları sonsuza dek belirsiz kalıyor, sistem
  paneli hiç dolmuyor, oturum veri yolu yoksa bildirimler tepsi yedeğine hiç
  düşmüyordu. 1.6.1'in iki testi bu yüzden 6.4'te başarısızdı. Yeni
  `DBusAsync::call` yardımcısı (bitmiş çağrıyı bir sonraki olay turunda
  teslim eder) dört çağrı noktasında da kullanılıyor.
- **`kill -INT <uykusuz>` sarılan komuta iletilmiyordu:** 1.6.1 "SIGINT
  terminalden gelir, komut zaten alır" varsaymıştı; yalnız uykusuz'a
  gönderilen SIGINT'te komut çalışmaya devam ediyor, uykusuz sessizce
  sonsuza dek bekliyordu (ikinci sinyal SIGKILL = 137). İlk sinyal artık
  türü ne olursa olsun komuta aynen iletilir ve stderr'e yazılır
  (`cli_signal_forwarded`); terminal Ctrl+C'sinde komut sinyali iki kez alır,
  zararsız. CLI sözleşme testi bu davranışa göre güncellendi (eski test hatalı
  davranışı kilitliyordu).
- **Bildirim yarışları (1.6.1 U6/U7):** aynı etiketle ardışık iki bildirim
  (ör. "pile geçildi" + hemen "devam iptal edildi") iki balon olarak
  yığılabiliyor; yanıtı gelmemiş bildirim kapatılamıyordu. Etiket başına
  "uçuşta" kuyruğu: yanıt gelince bekleyen notify/close uygulanır. Sahte
  Notifications sunucusuyla doğrulandı (`replaces_id` dolu, tek kimlik).
- **CLI çıktı sırası boruda tersti:** uyarılar stderr'e (tamponsuz), durum
  satırları stdout'a (boruda tam tamponlu) gidiyor; `2>&1 | tee log` ile
  "uyarı" satırı "uyanık tutuluyor"dan önce görünüyordu. stdout satır
  tamponlu.
- clang-tidy: `24 * 60` int çarpımının qint64'e örtük genişlemesi;
  `QJsonArray` üzerinde `QJsonValue&` ile döngü (her adımda kopya).

### Doğrulama (bu sürümde yapıldı, 1.6.1'de yapılamamıştı)
- Qt 6.4.2 / GCC 13 (Ubuntu 24.04): sıfır uyarı; 139 test fonksiyonu.
- ASan + UBSan altında tüm birim testleri temiz.
- clang-tidy (bugprone-*, performance-*): yukarıdaki iki bulgu dışında temiz.
- Sahte `org.freedesktop.login1` / `UPower` / `Notifications` ile canlı:
  GUI pil duraklat → Bekliyor → devam; Bekliyor'da Durdur ve `uykusuz stop`;
  bildirimden "İptal et"; Diller penceresi kur/güncelle/kaldır; CLI sözleşmesi
  (19 kontrol: çıkış kodları, SIGTERM/SIGINT iletimi, 128+n, zorla bitirme).

### Bilinçli olarak dokunulmayanlar
- 1.6.1'in U1 (acquire async), U3, U4, U5 kararları yerinde; gerekçeleri
  `docs/AUDIT.md`'de.

## 1.6.1 — 2026-10-10

Derin kod incelemesinin düzeltme sürümü (ayrıntı ve kanıtlar: `docs/AUDIT.md`).
Dışa dönük sözleşmeler (IPC satırları, `status --json` anahtarları, QSettings
anahtarları, dil paketi biçimi) değişmedi; tek istisna aşağıda.

### Kırılan değişiklik
- **Sinyalle ölen sarılan komutun çıkış kodu artık `128+n`** (SIGTERM → 143,
  SIGINT → 130). Eskiden Qt'nin verdiği ham sinyal numarası dönüyordu: SIGINT
  ile ölen komut **2** döndürüyor ve belgelenmiş "kullanım hatası" koduyla
  çakışıyordu (SIGHUP da 1 = "çalışma hatası" ile). `128+n` kabuk kuralıdır;
  eski değer hiç belgelenmemişti. Normal çıkış kodları aynen geçer.

### Düzeltmeler
- **Uykusuz'a gelen SIGTERM/SIGINT sarılan komutu öldürüyordu:** olay döngüsü
  kapanınca QProcess yıkımı komutu SIGKILL'liyor ve uykusuz **0** dönüyordu
  (yarıda kesilmiş yedekleme "başarılı" görünüyordu). Artık komut sürerken
  sinyal uygulamayı kapatmaz: SIGTERM komuta iletilir, terminaldeki Ctrl+C
  komuta zaten ulaşmıştır; uykusuz komutun bitmesini bekler ve onun koduyla
  çıkar. İkinci sinyal komutu zorla bitirir.
- **`--battery-resume` + sarılan komut:** pilde beklerken süre dolunca ya da
  devam başarısız olunca uygulama kapanıyor ve komutu öldürüyordu (1.5.1'de
  pil geçişi için kapatılan hatanın ikizi). Tüm çıkış kararları artık tek bir
  "komut sürüyorsa kapanma" kontrolünden geçer.
- **Sinyal işleyici async-signal-safe değildi:** `QMetaObject::invokeMethod`
  bellek ayırır ve kilit alır; sinyal yanlış anda gelirse kilitlenebilirdi.
  Yerine self-pipe + `QSocketNotifier`.
- **Süre uyarısı yanlış sırada ve yanlış birimde:** süre uyarı penceresinden
  kısaysa (`--for 4 --warn 1`) uyarı `start()` içinde senkron yayınlanıyor, CLI
  onu "uyanık tutuluyor" satırından ÖNCE basıyordu; metin de "~1 dk sonra"
  diyordu (gerçekte 4 sn). Uyarı artık oturum başladıktan sonra gelir; 60 sn
  altında saniye gösterilir (GUI bildirimi dahil). Yeni anahtarlar:
  `cli_end_warning_in`, `notify_end_warning_in`, `dur_secs`, `dur_mins`
  (tr/en/hu; `hu` paketi rev 2).
- **Paket güncellemesinden sonra `--name` izlemesi erken bitiyordu:** çalışan
  ikili silinince `/proc/<pid>/exe` hedefi `"… (deleted)"` olur; comm 15
  karakterde kesildiği için uzun adlı uygulama (ör. `gnome-text-editor`)
  hiç eşleşmiyor, oturum uygulama açıkken bırakılıyordu. Son ek atılıyor.
- **`status` yarım yanıtı okuyabiliyordu:** istemci ilk parçada dönüp
  `"ACTI"` okuyabiliyordu; artık satır sonuna kadar (süre sınırı içinde) bekler.
- **Bozuk ayar dosyası:** geçersiz `unitIndex` combobox'ı -1'e düşürüyor,
  "2 saat" sessizce 2 dakika sayılıyordu. Değerler arayüz aralığına getirilir;
  seçim indeksleri en yakına SIKIŞTIRILMAZ, varsayılana düşer (aralık dışı bir
  eylem indeksi "kapat"a yuvarlanmamalı). Anahtar adları aynı.
- **CLI çıktısında ham argv:** bilinmeyen komut, fazla argüman, `--pid`/`--name`
  değerleri, parser hataları ve sarılan komut satırı kontrol karakteri
  temizlenmeden basılıyordu (diğer yollar zaten temizliyordu).
- **`status`:** GUI'de süresiz oturum varken "Aktif · Aktif · süresiz"
  yazıyordu.
- **CLI:** pilde dolan süre dalında "bırakıldı" iki kez basılıyordu; pildeyken
  başlatılan `--battery-resume` oturumunda "duraklatıldı" satırı "uyanık
  tutuluyor" satırının üstünde kalıyordu.

### Optimizasyon
- **GUI açılışı D-Bus'ı beklemez:** `BatteryMonitor` kurucusundaki iki
  bloklayan `Get` (3'er sn sınır) async oldu (`Init::Async`, ilk durum
  `availableChanged` ile); sistem paneli `StatusReader::readAsync` ile
  okunur. Kurucudaki fazladan `ListInhibitors` kalktı — normal açılış onu iki
  kez, `--hidden` açılış görünmeyen panel için bir kez okuyordu. En kötü
  durumda (UPower/logind yanıt vermez) açılıştaki ~11 sn donma riski kalktı.
  CLI senkron kalır (tek seferlik, arayüz yok).
- **Ekran engelini bırakmak beklemez:** sonucu hiç kullanılmayan
  `UnInhibit`/`Close` yanıt beklemeyen `send()` ile gider; takılan bir servis
  "Durdur"u 2.5 sn donduramaz.
- **CLI saniyede bir boşuna uyanmıyor:** controller'ın 1 Hz geri sayım
  sinyali varsayılan olarak açıktı ve CLI hiç kapatmıyordu (8 saatlik oturum =
  28 800 gereksiz uyanma). Varsayılan artık kapalı; GUI pencere görününce açar.
- **/proc taraması:** üç kopya döngü tek, sıralamasız (`QDirIterator`) bir
  yardımcıya indi; ölçüm (315 süreç): `nameRunning` ıska ~3.5 → ~2 ms,
  `runningNames` ~2.7 → ~1.2 ms. Süreç seçici listesi (tüm `.desktop`
  dosyaları + /proc, ~25 ms) yalnızca "süreç" modu seçiliyken doldurulur.
- Açılışta ayarlar bir kez okunur (güncelleme denetimi için ikinci tam okuma
  kalktı).

### Temizlik
- Atıl: `Translator::isAvailable` (hiç çağrılmıyordu), MainWindow/main'de
  kullanılmayan başlıklar, testte çift include, eski `cli_end_warning` /
  `notify_end_warning` anahtarları.
- Eskimiş yorumlar (IPC `PAUSED` yanıtı, async D-Bus notları) güncellendi;
  metainfo'ya 1.6.0 ve 1.6.1 eklendi; man sayfası başarısız yıkıcı eylemi ve
  sinyal davranışını belgeliyor.

### Modernizasyon
- **`BatteryGuard`:** pil duraklatma/devam politikası (epizot kilidi, eşik,
  controller'dan fotoğraf, 5 sn süzgeç, "pilde dolan süre yıkıcı eylemi
  çalıştırmaz") GUI ve CLI'de iki ayrı, ayrışmış ve testsiz kopyaydı; tek
  sınıf oldu. Devamda `setWatch` yeniden çağrılmaz: duraklama sırasında geri
  dönüştürülen bir PID'e yeni başlangıç zamanıyla kilitlenilemez.
- **`CliSession`:** `runCli`'daki static yereller ve `suspendedClockRef()`
  hilesi tek yapıda.
- **`CliOptions`:** değer alan seçenekler parser ile ArgSplit arasında elle eş
  tutulan iki listeydi; artık tek tablo, eşliği test doğrular.
- **`IpcServer`:** tek-örnek IPC `runGui` içindeki lambdadan (tampon
  `setProperty("buf")`) test edilebilir bir sınıfa taşındı; sınırlar aynı
  (256 bayt, 2 sn, bağlantı başına tek komut, boş satır = SHOW, 0600 soket).
- `enum class WatchMode { None, Pid, Name }` sihirli 0/1/2'nin yerine;
  `watchTargetAlive()`.
- `closeEvent` içindeki `static bool hinted` üye oldu.
- Testler: 80 → 107 test fonksiyonu (`BatteryGuard`, `IpcServer`,
  `CliOptions`, async okuma, ayar aralıkları, silinen ikili, uyarı sırası) +
  `tests/cli_contract.sh` (çıkış kodları, sinyal yaşam döngüsü, çıktı
  temizliği; ctest'e kayıtlı, logind yoksa atlanır).

## 1.6.0 — 2026-10-10

Masaüstü bağımsızlığı (Plasma 6 / GNOME), depodan dil paketleri ve "çalışıyor
gibi görünüp çalışmayan" parçaların temizliği.

### Kırılan değişiklikler
- **`status` / `status --json`:** masaüstü güç/kilit AYARLARI artık okunmuyor;
  JSON'dan `auto_lock`, `screen_off`, `suspend` kalktı. Yerine yapılandırılmış
  `inhibitors` dizisi (`who`, `what`, `why`, `mode`, `uid`, `pid`), `logind`
  (ulaşılabildi mi) ve `uykusuz.paused` geldi.
- **Diller:** yalnız `tr` ve `en` gömülü. `hu` depo paketi oldu (Ayarlar →
  Diller… ile kurulur). Taban dili İngilizce: eksik anahtar artık Türkçe'ye
  değil İngilizce'ye düşer.

### Düzeltmeler
- **Sistem sekmesi Plasma 6'da kördü:** `powerdevilrc` şeması Plasma 6'da
  değiştiği (`[AC][Display]`, `[AC][SuspendAndShutdown]`, `…IdleTimeoutSec`)
  hâlde Plasma 5 grupları aranıyordu; panel gerçek ayarlar yerine "Varsayılan"
  yazıyordu (GNOME'da da öyle). Ayar okuma tamamen kaldırıldı (`KConfigLite`
  silindi); sekme yalnızca masaüstünden bağımsız canlı engelleyici listesini ve
  ayar sayfalarını açan butonları gösterir (KDE: Plasma 6 `kcm_…` ve Plasma 5
  modül adları; GNOME: `gnome-control-center power`).
- **Tepsisiz masaüstü (vanilla GNOME):** `isSystemTrayAvailable()` hiç
  sorulmuyordu; pencereyi kapatmak uygulamayı erişilemez bir tepsiye
  gizliyordu ve makine habersiz uyanık kalıyordu. Artık: boştayken kapatmak
  uygulamayı kapatır, oturum varken Küçült / Durdur ve çık / Vazgeç sorulur,
  ipucu metni duruma göre değişir; `--hidden` açılışta tepsi 10 sn içinde
  gelmezse pencere açılır.
- **Bildirimler tepsiye bağlıydı:** tüm bildirimler `QSystemTrayIcon::showMessage`
  ile gidiyordu — tepsi yoksa "2 dk sonra kapanacak" uyarısı dahil hiçbiri
  görünmeyebiliyordu. Yeni `Notifier` doğrudan `org.freedesktop.Notifications`
  kullanır (async, urgency byte olarak, aynı türden bildirim yığılmaz);
  süre sonu uyarısı **kritik** ve üzerinde **"İptal et" butonu** var. Servis
  yoksa tepsi balonuna düşer.
- **"Prize takılınca devam" tek başına işlemiyordu:** "pilde bırak" kapalıyken
  pilde yalnızca uyarı verildiğinden devam kutusu hiçbir şey yapmıyordu; artık
  ona bağlı (kapalıyken devre dışı). UPower yokken de tıklanabilir kalıyordu.
- **Bekleyen devam görünmez ve iptal edilemezdi:** pile geçince arayüz "Pasif"
  gösteriyor, fiş takılınca (günler sonra bile) oturum kendiliğinden
  başlıyordu. Artık **Bekliyor** durumu var (kapsül, geri sayım, tepsi, IPC
  `PAUSED`, `status --json` → `paused`); ana buton/`uykusuz stop` bekleyen
  devamı iptal eder. Yeni bir oturum başlatmak da eskisinin devamını geçersiz kılar.
- **Duraklama anlık görüntüsü arayüzden alınıyordu:** tepsiden hızlı başlatılan
  oturumda radyo butonları başka modu gösterebildiği için devam yanlış mod
  kurabiliyordu. Artık controller'ın gerçek oturum kimliğinden alınır
  (`screenRequested`, `watchMode`, `watchName`, `clock`, `isTimed`).
- **Oturum sürerken değiştirilebilen ama etkisiz ayar:** uyarı süresi oturum
  başında okunduğu hâlde oturum sırasında düzenlenebiliyordu; artık kilitli.
- **CLI çıkış kodu:** `QCommandLineParser::process()` bilinmeyen/değeri eksik
  seçenekte kendisi `exit(1)` yapıyordu; belgelenen "kullanım hatası = 2"
  tutmuyordu. `parse()` + açık 2.
- **Yanlış yazılmış komut GUI açıyordu:** `uykusuz stauts` artık "bilinmeyen
  komut" (2). GUI hiçbir pozisyonel argüman almaz.
- **Güncelleme denetimi:** depo henüz açık değilken/yayın yokken GitHub'ın 404'ü
  "denetim başarısız" olarak gösteriliyordu; artık "henüz yayınlanmış sürüm yok".
  HTTP hataları kısa kodla ("HTTP 403") raporlanır — Qt'nin uzun URL'li metni
  etikette kesiliyordu.
- **"Global kısayol ata" butonu atama yapmıyordu:** ayar sayfasını açıp komutu
  gösteriyordu; adı "Kısayol ayarlarını aç" oldu.
- **Süreç seçici:** `.desktop` Exec ayrıştırması `env A=1 prog`, `env -u X`,
  tırnaklı yollar ve symlink hedefini (ör. `google-chrome-stable`) doğru
  çözer; `flatpak run`/`sh -c` gibi eşlenemeyen başlatıcıları atlar; exe
  okunamayan süreçlerde comm'a bakar.

### Yeni: depodan dil paketleri
- Ayarlar → **Diller…**: gömülü, kurulu ve depodaki diller tek listede;
  Kur / Güncelle / Kaldır. Kurulan dile hemen geçilir. Ağa yalnız bu pencere
  açılınca çıkılır (`raw.githubusercontent.com`, API limiti yok); CLI asla çıkmaz.
- Depo düzeni: `lang/index.json` (kod, ad, rev, boyut, sha256) + `lang/<kod>.json`.
  Paket indirmede boyut sınırı, sha256, rev ve biçim sürümü doğrulanır; yazma
  atomiktir (`QSaveFile`). Depodan kurulan paket, index'e ulaşılamasa da
  "kurulu" görünür.
- **Dış kaynaklı metin doğrulaması** (indirilen VE elle atılan dosyalar):
  bilinmeyen anahtar, yer tutucusu İngilizceyle uyuşmayan değer, `<` içeren
  değer (QLabel zengin metin olarak çizip tıklanabilir sahte bağlantıya
  dönüşebiliyordu) ve kontrol karakteri (CLI'de terminal kaçışı) reddedilir,
  o anahtar İngilizce'ye düşer. Zengin metin etiketlerine giren çeviriler
  ayrıca kaçışlanır.
- İlk açılış dili sistem dilidir (kuruluysa); dil yalnızca kullanıcı seçince
  kaydedilir. `--lang` ile kurulu olmayan dil istenirse uyarı basılır.
- Arama sırası: `~/.config/uykusuz/lang` → `$XDG_DATA_DIRS/uykusuz/lang`
  (dağıtım paketleri) → `<binary>/lang` → gömülü.
- `tools/check_lang.py`: uygulamayla aynı kurallarla doğrular, `lang/index.json`
  üretir; CI index'in güncel olmadığını yakalar.

### Temizlik
- Depo dışı güvenlik raporu referansları test yorumlarından ve belgelerden
  kaldırıldı.
- README: tekrar eden özellik maddeleri birleştirildi; Windows "mimari hazır"
  iddiası kaldırıldı (backend arayüzü testlerde sahte backend içindir).
- `updateCheckOnStart` ayarı da `SettingsStore` üzerinden.
- CLI parser açıklamaları (hiç gösterilmeyen Türkçe sabitler) sadeleşti.
- Testler: 64 → 80 test fonksiyonu (22 yeni: dil doğrulama, depo paketleri,
  Exec ayrıştırma, engelleyici filtresi, oturum kimliği; 6 eskisi kaldırılan
  ayar okuma/Türkçe taban davranışıyla birlikte gitti).

## 1.5.3 — 2026-08-25
- **Okunabilirlik düzeltmesi:** pasif durum kapsülü `palette(bright-text)`
  kullanıyordu — açık temalarda beyazdır ve gri zeminde okunmuyordu. İkincil
  renkler artık rol adlarına güvenmek yerine paletten HESAPLANIR
  (windowText↔window karışımı): sürüm rozeti, ipucu/engelleyici/ortam
  satırları, Hakkında rozeti, pasif kapsül ve Durdur butonu her açık/koyu
  temada garanti kontrastlıdır. Tema canlı değiştirilirse (PaletteChange)
  renkler yeniden türetilir.

## 1.5.2 — 2026-08-25
- Hakkında sekmesi yeniden tasarlandı: ortalanmış kimlik bloğu (72 px ikon,
  ad, hap biçimli sürüm rozeti), ortalanmış açıklama/bağlantılar, güncelleme
  denetimi kendi "Güncellemeler" çerçevesinde. Renkler tema paletinden gelir
  (koyu/açık uyumlu). Sürüm ana penceredeki başlık rozetinde ve Hakkında'da
  görünür; her ikisi de CMake'teki tek kaynaktan üretilir.

## 1.5.1 — 2026-08-25

Bağımsız bir AI kod incelemesinin bulguları üzerine düzeltme sürümü.
Dört doğruluk hatası, üç sertleştirme, bir optimizasyon.

### Düzeltmeler (inceleme bulguları)
- **`--for` artık geçen süredir (monotonic):** duvar saatine bağlı "2 saat",
  NTP/elle saat ileri alınınca yıkıcı süre sonu eylemini ERKEN çalıştırabilirdi.
  Controller'a `Clock::Monotonic|Wall` ayrımı eklendi: `--for`/GUI "süre" →
  monotonic (saat değişimi etkilemez), `--until`/GUI "saate kadar" → duvar
  saati (08:30 her koşulda 08:30). Man sayfasında iki semantik de belgelendi.
- **PID kimliği:** başlangıç zamanı alınamayan PID "eşleşiyor" sayılıyordu —
  izlenen süreç kayıt anında ölüp PID geri dönüştürülürse oturum yabancı
  sürece kilitlenirdi. Kimliksiz eşleşme artık YOK; `setWatch` kimlik
  alamazsa izlemeyi reddeder, CLI bunu çıkış kodu 2 ile yansıtır.
- **`--battery-stop` + sarılan komut:** pil geçişi `app.quit()` üzerinden
  QProcess yıkımına gidiyor ve SARILAN KOMUTU ÖLDÜRÜYORDU (fişi çekmek
  yedeklemeyi kesiyordu). Yaşam döngüsü ayrıştırıldı: pil geçişi yalnızca
  engellemeyi bırakır, uygulama komut bitene dek bekler ve onun koduyla çıkar.
- **Başlangıçta zaten pilde:** yalnız *değişim* sinyali dinlendiğinden makine
  pildeyken başlatılan oturumda `--battery-stop`/eşik sessizce etkisizdi.
  CLI ve GUI artık başlatma anında mevcut pil durumunu da değerlendirir.
- **Yıkıcı eylem başarısızlığı = çıkış kodu 1:** suspend/poweroff başarısız
  olduğunda CLI 0 dönebiliyordu; man'daki sözleşmeyle eşitlendi.

### Sertleştirme
- IPC sunucusu akış çerçevelemesine geçti: '\n' görülene dek tamponlama,
  256 bayt sınır, satır sonu göndermeyen bağlantıya 2 sn ömür; GUI iş
  parçacığında artık hiçbir waitFor* yok. Aynı-UID güven sınırı man'da
  açıkça belgelendi.
- `login1Action` başarıyı "hata değil" yerine "gerçek yanıt" ile tanımlar.
- Güncelleme bağlantısı: https + github.com host doğrulaması (test edilebilir
  `sanitizeReleaseUrl`) VE HTML kaçışlama — doğrulama ve kaçışlama birbirinin
  yedeği.

### Optimizasyon / temizlik
- D-Bus çağrı zamanaşımı 5 sn → 2.5 sn: engelleme zincirinin en kötü durum
  GUI donması yarıya indi. (Backend'in tam async'e taşınması bilinçli olarak
  ayrı sürüme bırakıldı — durum makinesi refactor'ü gerçek logind olmadan
  doğrulanamaz.)
- Man sayfası sürümü CMake'ten üretilir (1.4.0'da kalmıştı); `--battery-*`
  seçeneklerinin UPower'sız best-effort olduğu belgelendi.
- `main.cpp`'de kullanılmayan `<QTime>`, `<QFile>` include'ları kaldırıldı.
- 8 yeni regresyon testi: PID kimlik reddi, end-action başarısızlık sinyali,
  iki saat türünde kalan süre/sona erme, URL doğrulama.

## 1.5.0 — 2026-08-24

### Yeni
- **Hakkında sekmesi:** sürüm, açıklama, kaktusdev.net / GitHub / MIT
  bağlantıları, Qt ve dağıtım bilgisi. Sürüm ayrıca ana pencere başlığının
  yanında küçük gri etiketle görünür.
- **Güncelleme denetimi (yalnız denetim, otomatik kurulum YOK):** GitHub
  Releases API'den son sürüm etiketi okunur, semver karşılaştırılır; yeni
  sürüm varsa Hakkında'da bağlantı + tepsi bildirimi. "Açılışta denetle"
  varsayılan KAPALI (gizlilik: kullanıcı izni olmadan ağa çıkılmaz), buton
  her zaman elle denetler. CLI asla ağa çıkmaz. Bozuk sürüm etiketi hiçbir
  zaman "güncelleme var" yanlış alarmı üretmez (testle kilitli).
- Otomatik kurulum bilinçli olarak eklenmedi: Linux'ta imzasız self-update
  güvenlik açısından yanlıştır; güncellemenin sahibi paket kanalıdır
  (apt/AUR/Flatpak).

## 1.4.0 — 2026-08-24

### Yeni
- **Süre sonu eylemi uyarısı:** uyku/hazırda/kapat eyleminden önce iptal
  edilebilir son uyarı. GUI'de bildirim + yalnızca uyarı anından eyleme kadar
  görünen kırmızı "İptal et" butonu; CLI'de `--warn DK` (varsayılan 2, 0=kapalı).
  Uyarı zamanlayıcısı da bitiş zamanlayıcısı gibi dilimlenir (int-ms taşması
  ve saat kayması güvenliği). İptal, eylemi Release'e düşürür; geri sayım sürer.
- **Pil devamlılığı:** "prize takılınca kaldığı yerden devam" — GUI kutusu ve
  CLI `--battery-resume`. Oturumun kimliği (mod, ekran, eylem, bitiş anı)
  duraklatmadan önce fotoğraflanır; bitiş anı duvar saatinde sabittir ve süre
  pilde dolarsa yıkıcı eylem çalıştırılmaz. AC oynaklığına 5 sn süzgeç.
  Eşik davranışı episode kilidiyle tek atımlıktır (flapping yapısal olarak
  imkânsız).
- **`status --json`:** sabit İngilizce anahtarlarla makine biçimi; çalışan
  GUI'nin durumu (`uykusuz.gui_running/active/remaining_secs`) IPC `STATUS`
  sorgusuyla dâhil edilir.
- **Paketleme:** man sayfası (`uykusuz.1`), bash/zsh tamamlamaları; tümü
  `cmake --install` ile yerleşir. Çıkış kodları belgelendi (man + README).

### Düzeltme
- Sarılan komut pil duraklaması sırasında biterse uygulama sonsuza dek
  bekliyordu (bu sürümde eklenen özelliğin kenar durumu; yayına çıkmadan
  yakalandı).

### Temizlik
- Atıl çeviri anahtarı `notify_battery_title` kaldırıldı.

## 1.3.0 — 2026-08-24

### Düzeltmeler
- **Derleme (blocker):** `<QtTypes>` başlığı Qt 6.5'te geldiği hâlde asgari
  sürüm 6.4 ilan ediliyordu; Ubuntu 24.04 / Debian 12 (Qt 6.4.2) üzerinde
  derleme kırılıyordu. `<QtGlobal>`'a dönüldü — kod artık Qt 6.4'ten en son
  kararlı 6.11 serisine kadar tek kaynaktan derlenir.
- **CLI komut ayrıştırma:** alt komutlar token taramasıyla değil, seçenek
  değerleri atlanarak İLK POZİSYONEL üzerinden tanınır. `run --name stop`
  artık çalışan GUI'ye STOP göndermez, `run --name help` yardım basıp çıkmaz.
  Sarılan komut yalnızca `--` sonrasından alınır; `run` sonrası serbest
  pozisyonel açıkça reddedilir.
- **Pil arayüzü:** UPower yokken devre dışı bırakılan pil kutuları ilk
  `refreshEnabled()` çağrısında yanlışlıkla geri etkinleşiyordu.
- **Bayat soket temizliği:** `XDG_RUNTIME_DIR` boşken göreli soket adı
  `QFileInfo` denetimini boşa çıkarıyordu; artık her durumda mutlak yol.
- `--for 0` sessizce süresiz moda dönüşüyordu; artık geçersiz sayılır.
- `--until 8:30` (tek haneli saat) kabul edilir.
- GUI tarafında `--lang=kod` biçimi de tanınır.

### İyileştirmeler
- **CLI tam çok dilli:** yardım metni dâhil tüm CLI çıktıları tr/en/hu çeviri
  dosyalarına taşındı (`--lang en help` artık İngilizce).
- **Durum paneli:** `SystemStatus` ham veri taşır, metin gösterim anında
  üretilir; dil değişiminde D-Bus/disk yeniden okunmaz. Panel tazelemesi
  yalnızca pencere görünürken yapılır.
- `.desktop` dosyası yeniden yazıldı: yerelleştirilmiş `Comment`/`Keywords`,
  `Categories`, `SingleMainWindow`, "Tepside başlat" eylemi.
- AppStream metainfo eklendi (`net.kaktusdev.uykusuz`) — Discover/GNOME
  Software görünürlüğü.
- GitHub Actions CI: Ubuntu 24.04 (Qt 6.4) + güncel Ubuntu matrisi; sürüm
  uyumsuzluğu sınıfı hatalar bir daha kaçmaz.

### Temizlik
- Atıl kod kaldırıldı: `SystemStatus::weAreInhibiting`,
  `InhibitorController::isTimed()`. `ArgSplit::Result::after` artık üretim
  kodunda da kullanılıyor (sarılan komutun tek kaynağı).

## 1.2.0
- Güvenlik denetimi bulgularının kapatıldığı sürüm (taşma, PID geri dönüşümü,
  terminal enjeksiyonu, yol doğrulama, soket izinleri vb.).
