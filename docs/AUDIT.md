# Uykusuz — kod incelemesi (AUDIT)

## Üçüncü tur (1.6.2 → 1.6.3)

Ortam: Qt 6.10.2 / g++ 15.2.0, Kubuntu (Plasma 6, Wayland). İkinci turun
değişiklikleri kod düzeyinde okundu, derlenip test edildi; dördü (T1, T3, T4,
T5) doğru bulundu ve aynen korundu.

| # | Konum | Kategori | Önem | Kanıt | Düzeltme |
|---|---|---|---|---|---|
| R1 | `main.cpp` sinyal işleyici (T2) | hata (gerileme) | yüksek | Ölçüldü, gerçek pty (`pty.fork` + `\x03`): SIGINT sayan komut 1.6.1'de `41 41 41` (bir kez), 1.6.2'de `42 42 41` (iki kez). T2'nin "Ctrl+C'de çift teslim zararsızdır" varsayımı yanlış: ikinci Ctrl+C birçok araçta zorla kapatmadır. Ayrıca her Ctrl+C'de yanıltıcı "sinyal iletildi" satırı. | `SA_SIGINFO`; kayıt (sinyal, `si_code > 0`) 2 bayt olarak self-pipe'tan geçer (PIPE_BUF altı, atomik). `si_code <= 0` (kill/sigqueue/tgkill) → ilet; çekirdek (`SI_KERNEL`=128, ölçüldü) → yalnız bekle. T2'nin düzelttiği `kill -INT` iletimi korunur. pty testleri: Ctrl+C tam bir kez; ikinci Ctrl+C → 137. |
| R2 | `Notifier.cpp` başarısızlık dalı (T3) | hata | düşük | Koddan + test: ilk Notify başarısız → `m_inFlight.take()` ile alınan `Pending::Kind::Notify` hiçbir yere gitmiyordu. | Kuyruktaki bildirim de `fallback`'e düşer. Test dikişi: servis adı parametresi + sanal `fallback`. |

Doğrulama: temiz Release ve Debug derleme 0 uyarı, ctest (110 birim test fonksiyonu + CLI
sözleşmesi 20 kontrol) yeşil, ASan+UBSan temiz, `check_lang.py --check-index` geçiyor.
Qt 6.4 bu makinede yok; yeni kod yalnızca POSIX (`sigaction`/`SA_SIGINFO`) ve
Qt 5'ten beri var olan API kullanır.

## İkinci tur (1.6.1 → 1.6.2)

Ortam: Qt **6.4.2** / GCC 13 (Ubuntu 24.04 — desteklenen taban), ASan+UBSan,
clang-tidy, sahte `org.freedesktop.login1` / `UPower` / `Notifications`
servisleri (python-dbus) + Xvfb/openbox ile canlı GUI. Birinci turun
"doğrulanamayanlar" listesindeki iki madde kapatıldı.

| # | Konum | Kategori | Önem | Kanıt | Düzeltme |
|---|---|---|---|---|---|
| T1 | `BatteryMonitor.cpp`, `StatusReader.cpp`, `Notifier.cpp` (4 `QDBusPendingCallWatcher`) | hata | **yüksek** | Ölçüldü: Qt 6.4'te bağlantısız veri yolunda `asyncCall()` bitmiş+hatalı döner, `finished` hiç yayınlanmaz (bağımsız 20 satırlık test programıyla doğrulandı; 1.6.1'in iki testi 6.4'te FAIL). GUI'de pil kutuları/panel sonsuza dek belirsiz, bildirimler yedeğe düşmez. | `src/DBusAsync.h`: bitmiş çağrı `QTimer::singleShot(0)` ile teslim edilir; dört nokta da bunu kullanır. 139/139 test. |
| T2 | `main.cpp` sinyal işleyici | hata | yüksek | Ölçüldü: `kill -INT <uykusuz>` → komut (`sleep 60`) yaşıyor, uykusuz bekliyor, ikinci INT → 137. 1.6.1'in "SIGINT terminalden gelir" varsayımı yalnızca Ctrl+C için doğruydu. | İlk sinyal `::kill(child, sig)` ile aynen iletilir + stderr satırı. `cli_contract.sh` güncellendi (eski test hatalı davranışı kilitliyordu). Ölçüldü: rc=130. |
| T3 | `Notifier.cpp` (1.6.1 U6/U7) | hata | orta | Ölçüldü: pil akışında aynı etiketle iki Notify `replaces_id=0`; yanıtı gelmemiş kritik uyarı kapatılamaz. | Etiket başına uçuşta kuyruğu (`m_inFlight`): yanıt gelince bekleyen notify/close uygulanır. Ölçüldü: ikinci bildirim `replaces=6`. |
| T4 | `main.cpp` `runCli` | hata (çıktı) | düşük | Ölçüldü: `run --for 2 --warn 1 --end suspend 2>&1 \| cat` → uyarı satırı "staying awake"ten ÖNCE. stderr tamponsuz, stdout boruda tam tamponlu; 1.6.1'in O2 düzeltmesi yalnızca terminalde görünür. | `setvbuf(stdout, nullptr, _IOLBF, 0)`. |
| T5 | `main.cpp:385`, `LangRepo.cpp:76` | modernizasyon | düşük | clang-tidy `bugprone-implicit-widening`, `performance-implicit-conversion-in-loop`. | `24LL * 60`; `const QJsonArray` + `const auto &`. |

Canlı doğrulanan ve **sorunsuz** bulunanlar (1.6.1'in tıklayamadığı akışlar):
pil duraklat → Bekliyor → AC ile devam (BatteryGuard); Bekliyor'da Durdur ve
`uykusuz stop`; bildirimden "İptal et"; Diller penceresi kur/güncelle/kaldır
(yerel HTTPS depo); süre uyarısı saniyeli metin; CLI sözleşmesi 19/19;
Y1/Y2/Y3 sinyal ve pil yolları; tepsisiz kapatma diyaloğu (1.6.0'da).

Atıl tarama: kullanılmayan çeviri anahtarı yok, çağrılmayan public fonksiyon
yok, şüpheli include yok (`QtGlobal`/`QVariant` meşru).

---

# Birinci tur (1.6.0 → 1.6.1)

Tarih: 2026-10-10 · Taban: `40b3afe` (1.6.0) · Ortam: Qt 6.10.2, g++ 15.2.0,
CMake 4.2.3, Kubuntu (Plasma 6, Wayland).

Satır numaraları taban sürüme (1.6.0) aittir. Her bulgu: konum · kategori ·
önem · kanıt · önerilen düzeltme. "Ölçüldü" yazan kanıtlar bu makinede
çalıştırılarak alındı; diğerleri koddan çıkarıldı ve gerekçesi yazıldı.

Taban ölçüm: temiz derleme 0 uyarı, 80 test fonksiyonu geçiyor,
`check_lang.py --check-index` geçiyor.

## Uygulama durumu (1.6.1)

25 bulgu (24'ü rapor aşamasında, D15 duman testinde bulundu): **24 uygulandı**,
1 bilinçli olarak uygulanmadı (D11 → U7).
Ayrıca 6 öneri/şüpheli bilinçli olarak uygulanmadı (U1–U6), gerekçeleri aşağıda.

| Bulgu | Commit |
|---|---|
| Y1, Y2, Y3, O1, (O6: `CliSession`) | `589d169` fix(cli): keep wrapped command alive on signals |
| D6 | `c6322de` WatchMode enum |
| O6 (`BatteryGuard`), D3, D4 | `73dddbc` share pause/resume policy |
| O2 | `7b49206` immediate warning after start, seconds |
| O5 | `ee5db65` strip " (deleted)" |
| D7 | `1f2b3c6` one unsorted /proc walk |
| O3, O4, D8 | `95d495e` non-blocking startup, no idle wakeups |
| O7 | `1f8372b` single option table |
| D1, D2 | `37b5967` IpcServer |
| D10, D9 (tekli yazma) | `9411434` settings fallback |
| D5, D9 (çift okuma), D13, D14 (yorum) | `e3264e3` dead code / includes |
| D12 | `439507b` strip control chars from argv output |
| D15 | `d97ccca` status "Active · Active" |
| D14 (metainfo, man) | sürüm commit'i |

Sonrası: temiz Release ve Debug derlemede 0 uyarı; ASan+UBSan altında
birim testleri ve CLI sözleşmesi temiz; 107 test fonksiyonu + 17 CLI
sözleşme kontrolü.

---

## Yüksek

### Y1 — Uykusuz'a gelen SIGTERM/SIGINT sarılan komutu öldürüyor, çıkış 0
- **Konum:** `src/main.cpp:240` (`onSigInt` → `quit`), `:583-587`
- **Kategori:** hata · **Önem:** yüksek
- **Kanıt (ölçüldü):**
  `uykusuz run -- sh -c 'sleep 5; echo CHILD_DONE' &` → 1 sn sonra
  `kill -TERM <uykusuz>` → çıktı `QProcess: Destroyed while process ("sh") is
  still running.`, **rc=0**, alt süreç yok. `app.quit()` olay döngüsünü
  bitiriyor, `QProcess` yıkıcısı komutu SIGKILL'liyor; `childRc` hiç
  yazılmadığı için 0 dönüyor. Sözleşme "sarılan komutun kodu" diyor; 0,
  yarıda kesilmiş bir yedeklemeyi başarılı gösterir. 1.5.1'de pil yolu için
  düzeltilen hata sınıfının sinyal yolundaki ikizi.
- **Düzeltme:** sarılan komut çalışırken sinyal uygulamayı kapatmaz.
  SIGTERM komuta iletilir (`terminate()`); SIGINT terminalden geldiyse
  komut onu zaten aldı (aynı süreç grubu), yalnızca beklenir. İkinci sinyal
  komutu zorla öldürür. Çıkış kodu komutun kodu olur.

### Y2 — Sinyalle ölen sarılan komutun çıkış kodu sinyal numarası
- **Konum:** `src/main.cpp:547-549`
- **Kategori:** hata (sözleşme) · **Önem:** yüksek
- **Kanıt (ölçüldü):** `uykusuz run -- sh -c 'kill -TERM $$'; echo $?` → **15**.
  Qt `CrashExit`'te `exitCode()` olarak sinyal numarasını verir. SIGINT ile
  ölen komut **2** döndürür: belgelenmiş "kullanım hatası" koduyla çakışır;
  SIGHUP 1 ("çalışma hatası") ile çakışır. Kabuk kuralı 128+n'dir.
- **Düzeltme:** `CrashExit` → `128 + sinyal`. Daha önce belgelenmemiş bir
  değerin değişmesi olduğu için CHANGELOG'da **kırılan değişiklik** olarak
  yazılır (gerekçe: eski değer belgelenmiş kodlarla çakışıyordu).

### Y3 — Pil duraklamasında süre dolarsa sarılan komut öldürülüyor
- **Konum:** `src/main.cpp:494-500` ve `:505-508`
- **Kategori:** hata · **Önem:** yüksek
- **Kanıt (koddan):** `run --for 1h --battery-resume -- yedek.sh`: fiş çekilir
  (oturum duraklar, komut sürer), 1 saatten uzun pilde kalınır, fiş takılır →
  5 sn sonra `dur <= 0` dalı `app.quit()` çağırır → `QProcess` yıkımı
  `yedek.sh`'ı öldürür. Devam başarısız olursa (`else app.quit()`) aynısı.
  Man sayfası "wrapped command keeps running and uykusuz keeps waiting for it"
  diyor. `activeChanged` yolu bu durumu `childRunning` ile koruyor; bu iki
  yol korumuyor.
- **Düzeltme:** tüm çıkış kararları tek bir `quitUnlessChild()` üzerinden.

---

## Orta

### O1 — Sinyal işleyicide async-signal-safe olmayan çağrı (şüpheli #4)
- **Konum:** `src/main.cpp:240`, `:438-439`
- **Kategori:** hata · **Önem:** orta
- **Kanıt:** `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` olay
  nesnesi ayırır (malloc) ve olay kuyruğu kilidini alır. Sinyal, ana iş
  parçacığı malloc ya da aynı kilit içindeyken gelirse kilitlenme/UB
  (POSIX signal-safety(7)). Çoğu zaman çalışır; garanti değildir.
- **Düzeltme:** self-pipe (`pipe2(O_CLOEXEC|O_NONBLOCK)`) + `QSocketNotifier`;
  işleyici yalnızca `write()` yapar (errno korunur), `sigaction(SA_RESTART)`.

### O2 — Uyarı "uyanık tutuluyor" satırından önce basılıyor; 60 sn altı "~1 dk" (şüpheli #10)
- **Konum:** `src/InhibitorController.cpp:113-117` (`armWarn` → senkron
  `onWarnTick`), `src/main.cpp:434`, `src/MainWindow.cpp:961`
- **Kategori:** hata · **Önem:** orta
- **Kanıt (koddan; yıkıcı eylem bu makinede denenmedi):** `--for 4 --warn 1
  --end suspend` → `start()` içinde uyarı penceresi süreden uzun olduğu için
  `endActionWarning` **start() dönmeden** yayınlanır; CLI bunu "uyanık
  tutuluyor" satırından önce basar. Metin `(4+59)/60 = 1` → "~1 dk sonra"
  (gerçekte 4 sn). GUI bildiriminde de aynı yuvarlama var. Mevcut test
  `warningImmediateWhenDurationShorterThanWindow` senkron davranışı
  kilitliyordu (REGRESYON işaretli değil).
- **Düzeltme:** anlık uyarı `m_warnTimer->start(0)` ile bir sonraki olay
  turuna ertelenir (davranış "hemen uyar" olarak kalır, yalnızca sıra
  düzelir). 60 sn altı saniye, üstü dakika gösterilir; yeni anahtarlar
  `cli_end_warning_in`, `notify_end_warning_in`, `dur_secs`, `dur_mins`
  (tr/en/hu). Eski `cli_end_warning`/`notify_end_warning` atıl kalır,
  kaldırılır.

### O3 — Açılış yolunda bloklayan D-Bus çağrıları (şüpheli #1)
- **Konum:** `src/BatteryMonitor.cpp:46-49` (kurucuda 2 × `Get`, 3 sn sınır),
  `src/MainWindow.cpp:100` (kurucuda `StatusReader::read()`) ve `:1285`
  (`showEvent`'te yeniden), `src/StatusReader.cpp:63-64`
- **Kategori:** optimizasyon · **Önem:** orta
- **Kanıt:** normal açılışta `ListInhibitors` iki kez çağrılıyor (kurucu +
  ilk `showEvent`); `--hidden` açılışta görünmeyen panel için bir kez. En
  kötü durumda (UPower/logind yanıt vermez) GUI açılışı 3+3+2.5+2.5 = 11 sn
  donar. Sağlıklı veri yolunda her çağrı ~1 ms; risk en kötü durumdur.
  (Önceki bir karar bunu bir donma görülene dek ertelemişti; bu kez açıkça
  istendi.)
- **Düzeltme:** GUI'de `BatteryMonitor` async başlar (`availableChanged`
  sinyali), panel `StatusReader::readAsync` ile tazelenir, kurucudaki gereksiz
  tazeleme kalkar. CLI senkron kalır (tek seferlik, arayüz yok).
  `LinuxBackend::releaseScreen` sonucu kullanılmayan `UnInhibit`/`Close`
  çağrısını bloklayarak yapıyor → yanıt beklemeyen `send()`'e çevrilir
  (aynı bağlantıda sıra korunur; istemci koparsa servisler engeli zaten
  düşürür).

### O4 — CLI saniyede bir boşuna uyanıyor
- **Konum:** `src/InhibitorController.h:101` (`m_uiTicks = true`), `src/main.cpp`
  (hiç kapatılmıyor; `remainingChanged`'e bağlanan da yok)
- **Kategori:** optimizasyon · **Önem:** orta
- **Kanıt:** süreli her CLI oturumunda 1 Hz `QTimer` çalışıyor ve dinleyicisi
  olmayan bir sinyal yayıyor; 8 saatlik `--for 8h` = 28 800 gereksiz uyanma.
  GUI bunu gizliyken kapatıyor, CLI hiç kapatmıyor.
- **Düzeltme:** CLI `setUiTicksEnabled(false)`.

### O5 — Güncellenen ikilide `--name` izlemesi erken bitiyor
- **Konum:** `src/ProcUtil.cpp:75-77` (`exeBaseOf`)
- **Kategori:** hata · **Önem:** orta
- **Kanıt (ölçüldü):** çalışan bir ikili silinince/güncellenince
  `readlink /proc/<pid>/exe` → `".../mysleep (deleted)"`. Taban ad
  `"mysleep (deleted)"` olur. comm 15 karakterde kesildiği için 15'ten uzun
  adlarda (`gnome-text-editor`, `thunderbird-bin` vb.) eşleşme tamamen
  kaybolur: `apt upgrade` sonrası `--name gnome-text-editor` oturumu 5 sn
  içinde "süreç bitti" sayılıp bırakılır, uygulama hâlâ açıkken. Süreç
  seçici listesinde de görünmez.
- **Düzeltme:** `" (deleted)"` son eki atılır; test: 15+ karakterli adla
  kopyalanıp silinen ikili.

### O6 — CLI ve GUI'de pil duraklatma mantığı iki kez yazılmış (şüpheli #3, #6)
- **Konum:** `src/main.cpp:400-510` (static yereller: `childRc`,
  `endActionFailed`, `suspendedForBattery`, `suspendedDeadline`,
  `suspendedEa`, `suspendedClockRef()`), `src/MainWindow.cpp:1003-1110`
  (`BatterySnapshot`, `m_acDebounce`, `m_battEpisodeHandled`)
- **Kategori:** modernizasyon · **Önem:** orta
- **Kanıt:** aynı politika (fotoğraf, 5 sn süzgeç, "pilde dolan süre yıkıcı
  eylemi çalıştırmaz", epizot kilidi) iki ayrı yerde, testi yok. Y3 yalnızca
  CLI kopyasında var — kopyalar ayrışmış. Static yereller `runCli`'ın
  durumunu süreç ömrüne bağlıyor ve test edilemez kılıyor.
  `suspendedClockRef()` static'i lambda yakalama kısıtını aşmak için yazılmış.
- **Düzeltme:** `BatteryGuard` (yeni, `src/BatteryGuard.{h,cpp}`): politika
  değerlendirme, fotoğraf, süzgeç, devam; GUI ve CLI aynı sınıfı kullanır,
  sahte backend ile birim testi. CLI'nin kalan durumu `CliSession`
  struct'ında; lambdalar ona bağlanır. İzleme (pid/isim) kimliği controller'da
  kalır, devamda `setWatch` yeniden çağrılmaz — PID modunda yeniden çağırmak,
  duraklama sırasında geri dönüştürülen PID'e yeni başlangıç zamanıyla
  kilitlenmek demekti (CLI zaten çağırmıyordu; ortak sınıf bunu korur).

### O7 — Değer alan seçenek listesi iki yerde (şüpheli #12)
- **Konum:** `src/ArgSplit.cpp:8-16` ↔ `src/main.cpp:289-299`
- **Kategori:** modernizasyon (hata önleme) · **Önem:** orta
- **Kanıt:** yorum "eş tutulur" diyor ama eşlik elle. Parser'a yeni bir
  değerli seçenek eklenip ArgSplit'e eklenmezse değeri komut sanılır:
  `run --yeni stop` çalışan GUI'ye STOP gönderir (1.3.0'da kapatılan hata
  sınıfı). `main.cpp:328` dalı yalnızca bu ayrışma olursa çalışır.
- **Düzeltme:** `src/CliOptions.{h,cpp}` — seçenekler tek tabloda; parser
  ondan kurulur, `ArgSplit` değerli anahtarları ondan türetir; test eşliği
  doğrular.

---

## Düşük

### D1 — IPC tamponu `setProperty("buf")`; IPC kodu test edilemez (şüpheli #7)
- **Konum:** `src/main.cpp:647-673`
- **Kategori:** modernizasyon · **Önem:** düşük
- **Kanıt:** QVariant üzerinden QByteArray kopyalama her `readyRead`'de;
  çerçeveleme mantığı `runGui` içinde lambda olduğu için hiç test yok.
- **Düzeltme:** `IpcServer` sınıfı (`src/IpcServer.{h,cpp}`): bağlantı başına
  tampon `QHash` üyesinde, 256 bayt / 2 sn sınırları aynen; istemci yardımcıları
  (`Ipc::socketPath/send/query`) aynı dosyada; çerçeveleme testleri.

### D2 — `queryGui` yarım satırı yanıt sayabilir
- **Konum:** `src/main.cpp:138-140`
- **Kategori:** hata · **Önem:** düşük
- **Kanıt:** `waitForReadyRead` ilk parçada döner; `readLine()` satır sonu
  gelmeden "ACTI" döndürebilir → `status` GUI'yi "Pasif" gösterir. Yerel
  sokette nadir, ama sunucu tarafında aynı varsayım bilinçli olarak
  reddedilmişti (akış çerçevelemesi).
- **Düzeltme:** `canReadLine()` olana dek süre sınırı içinde bekle.

### D3 — "bırakıldı" iki kez basılıyor
- **Konum:** `src/main.cpp:498` + `:584`
- **Kategori:** hata · **Önem:** düşük
- **Kanıt:** pilde dolan süre dalında `cli_released` basılıp `quit`, sonra
  `exec()` dönüşünde yine basılıyor.
- **Düzeltme:** O6 kapsamında; dalda "süre pilde doldu" bilgisi basılır,
  "bırakıldı" yalnızca çıkışta.

### D4 — Başlangıçta pildeyse "duraklatıldı" satırı "uyanık tutuluyor"dan önce
- **Konum:** `src/main.cpp:540-541` ↔ `:560-581`
- **Kategori:** hata · **Önem:** düşük
- **Kanıt:** `--battery-resume` ile pildeyken başlatılınca önce "pile
  geçildi, duraklatıldı", sonra ">> ... uyanık" basılır; son satır yanlış
  durumu söyler.
- **Düzeltme:** ilk pil değerlendirmesi durum satırından sonra.

### D5 — `closeEvent` içinde `static bool hinted` (şüpheli #11)
- **Konum:** `src/MainWindow.cpp:1301`
- **Kategori:** modernizasyon · **Önem:** düşük
- **Düzeltme:** üye değişken.

### D6 — `setWatch(int mode)` sihirli 0/1/2 (şüpheli #5)
- **Konum:** `src/InhibitorController.h:40-43,64,104`; kullanımlar
  `main.cpp:517,523`, `MainWindow.cpp:818,821,857,1051,1101`
- **Kategori:** modernizasyon · **Önem:** düşük
- **Düzeltme:** `enum class WatchMode { None, Pid, Name }`.
  `AppSettings::mode` (QSettings `mode` anahtarı, arayüz modu 0-3) ayrı bir
  kavramdır, değişmez.

### D7 — /proc taraması üç kez yazılmış, her seferinde sıralanıyor (şüpheli #2)
- **Konum:** `src/ProcUtil.cpp:89-124,206-232`
- **Kategori:** optimizasyon/modernizasyon · **Önem:** düşük
- **Kanıt (ölçüldü):** `nameRunning` (ıska) ~3.5 ms, `runningNames` ~2.7 ms,
  `runningApps` 25-37 ms (261 .desktop + 315 süreç). `QDir::entryList`
  varsayılanı ada göre sıralamadır; sonuç zaten küme/sıralı listeye
  dönüştürülüyor. `runningApps` içindeki `runningNames` geri düşüşü
  MainWindow'daki geri düşüşle aynı işi yapıyor.
- **Düzeltme:** tek `forEachOwnProcess` yardımcısı (`QDirIterator`,
  sırasız, erken çıkışlı); geri düşüş tek yerde (MainWindow).

### D8 — Süreç listesi her açılışta taranıyor
- **Konum:** `src/MainWindow.cpp:96`
- **Kategori:** optimizasyon · **Önem:** düşük
- **Kanıt:** 25-37 ms (ölçüldü) ve tüm .desktop dosyaları, mod "süreç" değilse
  ve `--hidden` açılışta da.
- **Düzeltme:** yalnızca "süreç" modu seçiliyken (açılışta seçiliyse ya da
  seçildiğinde) ve ⟳ ile.

### D9 — Açılışta ayarlar iki kez okunuyor (şüpheli #9)
- **Konum:** `src/MainWindow.cpp:602` (`wire()` yalnız `updateCheckOnStart`
  için `SettingsStore::load()`), `:1205`
- **Kategori:** optimizasyon · **Önem:** düşük
- **Kanıt:** QSettings erişimi tamamen `SettingsStore` üzerinden — tutarlılık
  sağlam; tek fazlalık bu ikinci tam okuma. `saveLanguage` ve
  `saveUpdateCheckOnStart` aynı 4 satırı tekrarlıyor.
- **Düzeltme:** açılış denetimi `loadSettings`'te zaten okunan değerden;
  tekli yazma ortak yardımcıya.

### D10 — Bozuk ayar dosyası sessizce yanlış mod seçtiriyor
- **Konum:** `src/SettingsStore.cpp:18-35`
- **Kategori:** hata · **Önem:** düşük
- **Kanıt:** `unitIndex=7` → `QComboBox::setCurrentIndex(7)` geçersiz, indeks
  -1 kalır; `computeDuration` `currentIndex()==0` değil diye **dakika**
  sayar ("2 saat" → 2 dakika). `endActionIndex`, `mode`, eşik, uyarı da
  aralık dışı olabilir.
- **Düzeltme:** `load()` değerleri geçerli aralığa sıkıştırır (anahtar adları
  değişmez).

### D11 — Yanıtı gelmemiş bildirim kapatılamıyor
- **Konum:** `src/Notifier.cpp:76-80`
- **Kategori:** hata · **Önem:** düşük
- **Kanıt:** `closeTag` kimliği henüz gelmemiş (async yanıt bekleyen) etiket
  için hiçbir şey yapmaz; yanıt sonra gelir ve bildirim kalır. Kritik süre
  sonu uyarısı `secsLeft=0` ile `timeout=0` (hiç kapanmaz) alabilir.
- **Düzeltme:** bekleyen kapatma kümesi; yanıt gelince kapatılır.

### D12 — Komut satırı kaynaklı metin bazı yerlerde ham basılıyor
- **Konum:** `src/main.cpp:313,329,336,370,378,561,565,571,574`
  (`:44` ve `:269` temizliyor)
- **Kategori:** modernizasyon (tutarlılık) · **Önem:** düşük
- **Kanıt:** argv kullanıcının kendisinden gelir — güven sınırı değil; ama
  betik içinden dış veriyle çağrıldığında aynı sınıf kaçış dizisi riski.
  Mevcut kural ("terminale giden dış metin temizlenir") yarım uygulanmış.
- **Düzeltme:** hepsi `TextSanitize::forTerminal` üzerinden.

### D13 — Atıl kod ve başlıklar
- **Kategori:** atıl · **Önem:** düşük
- `Translator::isAvailable` (`src/Translator.cpp:226`, `.h:54`) hiç çağrılmıyor.
- `src/MainWindow.cpp`: `<QFormLayout>`, `<QFrame>`, `<QSettings>`, `<QDir>`,
  `<QFile>`, `<QFileInfo>`, `<QTextStream>` kullanılmıyor.
- `src/main.cpp`: `<QSettings>` kullanılmıyor.
- `tests/uykusuz_tests.cpp`: `"ProcUtil.h"` iki kez.
- Çeviri anahtarları: taramada kullanılmayan anahtar yok (her anahtar
  `src/` altında geçiyor), eksik anahtar yok.
- CMake: atıl girdi bulunmadı.

### D14 — Eskimiş yorum ve belgeler
- **Kategori:** atıl · **Önem:** düşük
- `src/MainWindow.h:33-35` `handleIpc` yorumu `PAUSED` yanıtını bilmiyor.
- `resources/net.kaktusdev.uykusuz.metainfo.xml` 1.6.0 sürümünü içermiyor
  (son kayıt 1.5.3).
- Man sayfası `EXIT STATUS 1` başarısız yıkıcı eylemi saymıyor (README sayıyor).

### D15 — `status` satırı "Aktif · Aktif · süresiz" diyor (duman testinde bulundu)
- **Konum:** `src/main.cpp:226` (taban)
- **Kategori:** hata · **Önem:** düşük
- **Kanıt (ölçüldü):** GUI'de süresiz oturum açıkken `uykusuz status` →
  `Uykusuz: Aktif · Aktif · süresiz`. `count_indef` zaten "Aktif · süresiz";
  önüne `status_active` bir kez daha ekleniyordu.
- **Düzeltme:** yalnızca `count_indef`. Bu satır yalnızca çalışan GUI'ye
  karşı üretildiği için birim testi yok; düzeltme aynı canlı adımın
  tekrarıyla doğrulandı (tr ve en).

---

## Bilinçli olarak uygulanmayanlar

### U1 — `LinuxBackend::acquire` async'e taşınmadı
`acquire()`'ın bool dönüşü controller'ın tek işlevsel garantisini taşıyor
("engel kurulamadıysa aktif olunmaz"). Async'te araya bir "başlıyor" durumu
girer: IPC `STATUS` yanıtı (`ACTIVE|PAUSED|IDLE`) bunu ifade edemez — sözleşme
değişir; CLI de zaten senkron bekler. Açılış yolunda değildir (yalnızca
kullanıcı başlatınca). Yanıtı kullanılmayan bırakma çağrıları O3'te async
yapıldı; kurulumun en kötü durumu 2.5 sn × zincir olarak kalır.

### U2 — `Translator::available()` önbelleği eklenmedi (şüpheli #8)
Ölçüldü: `available()` 1.2 ms (gömülü 2 dil). Çağrı yerleri açılış (combo +
sistem dili) ve dil penceresi — sıcak yol değil. Önbellek, kurulum/kaldırma ve
elle atılan dosyalar için geçersiz kılma karmaşası getirir; kazanç
milisaniyenin altında. `isAvailable` atıl olduğu için silindi (D13).

### U3 — Komutsuz seçenekler ("uykusuz --for 2h") GUI açmaya devam ediyor
CLI'ye yönlendirmek yanlış: X11 oturum yöneticisi geri yüklemede `-session`
gibi Qt'nin kendi seçeneklerini geçirir; bilinmeyen seçeneği kullanım hatası
saymak oturum geri yüklemeyi kırar.

### U4 — `--for` + `--until` / `--pid` + `--name` birlikte kabul ediliyor
Biri sessizce öncelik alıyor (`--for`, `--pid`). Reddetmek CLI davranış
değişikliğidir ve istenmedi; not olarak bırakıldı.

### U5 — UPower uygulamadan sonra başlarsa pil özellikleri kapalı kalıyor
`NameOwnerChanged` izlemesi gerekir; nadir senaryo, ayrı iş.

### U7 — D11 (yanıtı gelmemiş bildirimin kapatılması) uygulanmadı
Doğru düzeltme (bekleyen-kapatma kümesi) basit, ama sınanması oturum veri
yolunda sahte bir `org.freedesktop.Notifications` sunucusu gerektirir; CI'da
oturum veri yolu yok. Testsiz davranış değişikliği yapılmadı. Pencere
milisaniyeliktir (uyarı ile eylem arasındaki süre, Notify yanıtından kısa
olmalı).

### U6 — Aynı etiketle ardışık iki bildirim yarışında yığılma
İlk `Notify` yanıtı gelmeden ikincisi gönderilirse `replaces_id=0` ile iki
balon çıkabilir. Milisaniyelik pencere; D11'deki bekleyen-kapatma ile birlikte
ele alınmadı (karmaşıklık/kazanç).

---

## Doğrulanamayanlar

- **Qt 6.4 derlemesi:** bu makinede 6.4 yok (6.10.2). Kullanılan tüm yeni
  API'ler (`QDBusPendingCallWatcher`, `QSocketNotifier`, `QDirIterator`,
  `QCommandLineOption::valueName/names`) Qt 5 döneminden beri mevcut; yine de
  kesin doğrulama CI'nin `ubuntu-24.04` işinde.
- **`--until` yaz saati boşluğu:** Qt 6.10'da `QDateTime(gün, 02:30)` geçiş
  gününde geçerli ve 03:30'a kaydırılıyor (ölçüldü, `TZ=Europe/Berlin`).
  Qt 6.4'te geçersiz dönerse `until()` 0 ile `ok=true` döndürür ve oturum
  süresiz olur; 6.4'te ölçülemedi.
- **Askıya alma sırasında monotonic süre:** `QElapsedTimer`/`QTimer`
  CLOCK_MONOTONIC kullanır; kullanıcı engele rağmen makineyi elle uyutursa
  uykuda geçen süre `--for`'a sayılmaz. Bu bir tasarım tercihi mi hata mı
  (README "geçen zaman" diyor) karar gerektirir; değiştirilmedi.
- **GUI etkileşimi:** gerçek oturumda ekran görüntüsüyle kontrol edildi:
  açılış (tr), dört sekme başlığı, aktif/pasif durum, `--lang en` ile açılış.
  Tıklama gerektiren akışlar bu oturumda denenemedi: çalışma anında dil
  combo'su, diğer sekmelerin içeriği, Diller penceresi, süreç modu seçimi,
  tepsi menüsü, bildirimdeki "İptal et".
- **D-Bus servisi takılması:** async yolların "servis hiç yanıt vermez"
  davranışı simüle edilmedi; yalnızca kod ve sağlıklı veri yolunda ölçüldü.
- **Yıkıcı bitiş eylemleri** (suspend/hibernate/poweroff) gerçek oturumda
  denenmedi (görev kuralı); yalnızca `FakeBackend` testleriyle.
