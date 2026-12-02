# Uykusuz

PC'yi uyanık tutan, zamanlayıcılı, sistem tepsili araç — **GUI + CLI**, tek binary.
C++20 · Qt6 · systemd-logind + ScreenSaver/xdg-desktop-portal D-Bus. Linux.

## Özellikler

- **Uyanık tut** — sistemin uyumasını/askıya alınmasını engeller (logind).
- **Ekran (tercihli)** — kapalıyken ekran normal kilitlenir; açıkken ekran da açık kalır.
- **Zamanlayıcı** — süresiz / belirli süre / belirli saate kadar (en fazla 30 gün).
  "Süre" geçen zamandır (saat değişimi etkilemez), "saate kadar" duvar saatidir.
- **Süre dolunca** — sadece bırak · uyku · hazırda beklet · kapat.
- **Güvenli süre sonu** — yıkıcı eylemden önce iptal edilebilir uyarı (varsayılan
  2 dk). GUI'de **bildirimdeki "İptal et" butonu** ve penceredeki kırmızı buton;
  CLI'de `--warn`. Uyarı penceresi süreden uzunsa uyarı hemen verilir.
- **Süreç-farkında** — CLI: `--pid`, `--name`, `-- komut`; GUI: çalışan
  uygulamalardan seç, o kapanınca bırak.
- **Pil** — pile geçince bırak ya da uyar (pil dönemi başına bir kez);
  GUI'de "% altına düşünce bırak" eşiği; "prize takılınca kaldığı yerden devam".
  Duraklama sırasında arayüz **Bekliyor** durumundadır, **Durdur** bekleyen devamı
  iptal eder. Bitiş anı duvar saatinde sabittir; süre pilde dolarsa yıkıcı eylem
  ÇALIŞTIRILMAZ. AC titremesine 5 sn süzgeç.
- **Canlı engelleyici listesi** — "şu an uykuyu kim engelliyor" (logind; her
  masaüstünde aynı).
- **Tepsi + bildirimler** — durum, hızlı süreler, aç/kapa. Bildirimler tepsiden
  bağımsız olarak doğrudan `org.freedesktop.Notifications` üzerinden gider.
- **Tepsisiz masaüstü** (vanilla GNOME) — algılanır: boştayken pencereyi kapatmak
  uygulamayı kapatır, oturum varken ne olacağı sorulur; `--hidden` açılışta tepsi
  10 sn içinde gelmezse pencere açılır. Görünmez kalan uygulama yoktur.
- **Çok dilli** — Türkçe, İngilizce ve Macarca gömülü. Bkz. [Diller](#diller).
- **CLI** — başsız (SSH) çalışır; `status --json` (sabit İngilizce anahtarlar),
  man sayfası, bash/zsh tamamlamaları, belgelenmiş çıkış kodları.
- **Tek örnek + kontrol** — ikinci açılış mevcut pencereyi öne getirir;
  `uykusuz toggle|stop|start` çalışan GUI'yi kontrol eder (kısayola bağlanır).
- **Otomatik başlatma** — oturum açılışında tepside sessiz başlar.
- **İz bırakmaz** — yazdığı her yol tek listede (`uykusuz paths`);
  `uykusuz uninstall` ya da Ayarlar → Kaldır… hepsini siler ve kalanı raporlar.
- **Güncelleme denetimi** — isteğe bağlı GitHub sürüm denetimi (varsayılan kapalı,
  yalnız bildirim; otomatik kurulum bilinçli olarak yok — o iş paket kanalınındır).

## Kurulum

Derleyici gerekmez. Sürüm sayfasından `uykusuz-<sürüm>-linux-x86_64.AppImage`
ve `SHA256SUMS` dosyalarını indir:

```bash
sha256sum -c SHA256SUMS --ignore-missing
chmod +x uykusuz-*-linux-x86_64.AppImage
./uykusuz-*-linux-x86_64.AppImage install
```

`install` programı `~/.local/bin/uykusuz` olarak kopyalar; menü girdisini,
ikonu, man sayfasını ve bash/zsh tamamlamalarını `~/.local/share` altına yazar
(sudo'suz, içerik AppImage'ın içinden gelir). Güncellemek için yeni AppImage
ile `install`'ı yeniden çalıştır. Kaldırmak için `uykusuz uninstall` ya da
Ayarlar → Kaldır…. zsh tamamlaması için `~/.local/share/zsh/site-functions`
`fpath`'e eklenmelidir.

AppImage çalışmak için `fusermount3` (fuse3 paketi) ister; yoksa
`APPIMAGE_EXTRACT_AND_RUN=1 ./uykusuz-…AppImage install` ile çalışır.

## Derleme (geliştirici)

```bash
sudo apt install build-essential cmake qt6-base-dev qt6-svg-dev   # Debian/Kubuntu/Ubuntu
# Manjaro/Arch:  sudo pacman -S base-devel cmake qt6-base qt6-svg
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
./build/uykusuz install          # isteğe bağlı: bu derlemeyi kullanıcıya kur
```

> build/ taşınabilir değildir; başka yola kopyalarsan `rm -rf build` ile sıfırla.

Sürüm AppImage'ı bu makinede, dağıtımın Qt'siyle üretilir (kapsayıcı yok;
glibc tabanı derleyen makineninkidir): `tools/build-appimage.sh`. Sabitlenmiş
araçları (sha256 ve imza denetimli) `.appimage-tools/` altına bir kez indirir,
derleme uyarısız ve tüm testler geçmeden paketlemez, sonucu
`tests/appimage_smoke.sh` ile geçici bir HOME'da sınar ve
`dist/uykusuz-<sürüm>-linux-x86_64.AppImage` + `dist/SHA256SUMS` yazar.

## Kullanım

GUI:
```bash
uykusuz                          # ya da uygulama menüsünden
```

CLI:
```bash
uykusuz run                      # süresiz, Ctrl+C ile durur
uykusuz run --for 2h             # 2 saat (üst sınır 30 gün)
uykusuz run --for 90m --screen   # 90 dk, ekran da açık
uykusuz run --until 08:30        # sabah 08:30'a kadar
uykusuz run --for 1h --end suspend   # süre dolunca uyku (hibernate/poweroff da olur)
uykusuz run --name rsync         # rsync bitene kadar
uykusuz run -- ./islem.sh        # komut bitene kadar
uykusuz run --for 2h --battery-stop  # pile geçince bırak
uykusuz status                   # uykuyu engelleyenler + GUI durumu
uykusuz status --json | jq .uykusuz.paused
uykusuz --lang en help           # dil seçimi
uykusuz --gui                    # argümanlıyken GUI'yi zorla
uykusuz paths                    # uygulamanın yazdığı her dosya/klasör, var mı yok mu
uykusuz uninstall --dry-run      # neyin silineceğini göster, dokunma
uykusuz uninstall                # kaldır; ayarları da silmeyi sorar (Enter = evet)
uykusuz uninstall --keep-data    # kaldır, config.toml ve state.toml kalsın
```

## Uyumluluk

- **Linux (systemd)**: Kubuntu, Debian, Ubuntu, Manjaro, Arch, Fedora. Çekirdek
  (uyku engeli, zamanlayıcı, süre sonu eylemi, engelleyici listesi) masaüstünden
  bağımsızdır: KDE Plasma 5/6, GNOME, XFCE, Cinnamon aynı kodla çalışır.
- **Kapak**: 2.0.0'dan itibaren kapağı kapatmak engellenmez; kapak kapanınca
  masaüstünün/logind'in ayarı (`HandleLidSwitch`) uygulanır. Kapak kapalıyken
  uyanık kalmak için: `systemd-inhibit --what=handle-lid-switch uykusuz run ...`
- **Ekran engeli zinciri**: önce `org.freedesktop.ScreenSaver`, o yanıt vermezse
  `org.freedesktop.portal.Inhibit` (GNOME, Wayland ve Flatpak). İkisi de
  kurulamazsa uyku engeli yine tutar ve kullanıcı uyarılır.
- **Qt**: taban **6.4** (Ubuntu 24.04 / Debian 12), en son kararlı **6.11** serisine
  kadar tek kaynaktan derlenir. 6.5+ gerektiren başlıklar bilinçli olarak kullanılmaz;
  CI her iki uçta derler.
- **CMake**: 3.22+.
- **Wayland notu**: Wayland odak çalmaya izin vermez; ikinci açılışta pencere öne
  gelmek yerine görev çubuğunda vurgulanabilir.

## Diller

Gömülü: `tr`, `en`, `hu`. Taban İngilizce'dir: bir dilde eksik ya da geçersiz
anahtar İngilizce'ye düşer. İlk açılışta sistem dili (gömülüyse) kullanılır; dil
yalnızca kullanıcı seçtiğinde kaydedilir. Diller yalnızca ikilinin içinden
okunur; dışarıdan dil paketi klasörü yoktur.

**Çevirmen için:**

1. `resources/lang/en.json`'u `resources/lang/<kod>.json` olarak kopyala (`de`, `pt_BR` …).
2. `_name` (görünen ad) ve `_format: 1` ekle; tüm metinleri çevir (eksik anahtar kabul edilmez).
3. Dosyayı `resources/icons.qrc`'ye ve `src/Translator.cpp`'deki `kEmbeddedCodes`'a ekle.
4. `python3 tools/check_lang.py` ile doğrula, PR aç.

Kurallar (uygulama da aynısını uygular, ihlal eden anahtar İngilizce'ye düşer):
yalnızca `en.json`'daki anahtarlar; `%1`, `%2` … yer tutucuları İngilizcedekiyle
aynı küme; `<` yok (zengin metin olarak çizilir); kontrol karakteri yok
(`\n` serbest).

## Global kısayol

Bir tuşa (ör. Meta+U) şunu bağla:

```
uykusuz toggle
```

(`stop`, `start` de bağlanabilir.) KDE'de: Sistem Ayarları → Klavye → Kısayollar →
Yeni Ekle → Komut ya da Betik. GNOME'da: Ayarlar → Klavye → Özel Kısayollar.

## Yapı

```
src/InhibitBackend.{h,cpp}      Inhibit arayüzü + factory (testlerde sahte backend)
src/LinuxBackend.{h,cpp}        logind + ScreenSaver/portal uygulaması
src/InhibitorController.{h,cpp} Zamanlayıcı + durum (backend-agnostik)
src/BatteryGuard.{h,cpp}        Pil politikası: duraklat/devam, süzgeç (GUI+CLI ortak)
src/StatusReader.{h,cpp}        Canlı engelleyici listesi (logind ListInhibitors)
src/BatteryMonitor.{h,cpp}      UPower: AC/pil + yüzde
src/Notifier.{h,cpp}            org.freedesktop.Notifications (eylem butonlu), tepsi yedeği
src/Translator.{h,cpp}          Çeviri: gömülü diller, en tabanı, metin doğrulaması
src/SettingsStore.{h,cpp}       config.toml (tercihler) + state.toml (son değerler), 0600
src/FlatToml.{h,cpp}            Düz TOML alt kümesi okuyucu/yazıcı (bağımlılıksız)
src/PathRegistry.{h,cpp}        Uygulamanın yazdığı her yolun tek listesi (`uykusuz paths`)
src/Installer.{h,cpp}           `uykusuz install`: ikili + masaüstü dosyaları (içerik ikilide gömülü)
src/Uninstaller.{h,cpp}         `uykusuz uninstall` / Ayarlar → Kaldır…: sil, yeniden denetle, raporla
src/SelfPath.{h,cpp}            Diskteki program dosyası ($APPIMAGE ya da çalışan ikili)
src/Autostart.{h,cpp}           XDG autostart .desktop dosyası
src/ProcUtil.{h,cpp}            /proc süreç yardımcıları, .desktop Exec ayrıştırma
src/ArgSplit.{h,cpp}            "--" bölme + CLI sınıflandırma
src/CliOptions.{h,cpp}          CLI seçeneklerinin tek tablosu (parser + ArgSplit)
src/IpcServer.{h,cpp}           Tek-örnek IPC: satır çerçeveleme, istemci yardımcıları
src/TimeParse.{h,cpp}           Süre/saat ayrıştırma
src/LangCode.{h,cpp}            Dil kodu doğrulama
src/TextSanitize.{h,cpp}        Dış kaynaklı metnin terminale güvenli basımı
src/UpdateCheck.{h,cpp}         GitHub sürüm denetimi (yalnız bildirim)
src/MainWindow.{h,cpp}          Arayüz + tepsi
src/main.cpp                    GUI/CLI ayrımı, komut satırı, tek-örnek IPC
resources/                      SVG ikonlar, gömülü diller (tr, en, hu), metainfo
tools/check_lang.py             Dil doğrulama (CI)
tools/build-appimage.sh         Sürüm AppImage'ı + SHA256SUMS (dist/)
packaging/                      man sayfası, bash/zsh tamamlamaları
tests/                          birim testleri, CLI sözleşmesi, kurulum gidiş-dönüşü, AppImage denetimi
```

## Testler

```bash
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
python3 tools/check_lang.py
```

Kapsam: süre ayrıştırma ve taşma (`TimeParse`); çeviri — en tabanı, yalnızca
gömülü diller, metin doğrulaması (yer tutucu, `<`, kontrol karakteri, bilinmeyen
anahtar, boyut, biçim sürümü), sistem diline göre seçim (`Translator`); süreç yardımcıları, PID kimliği ve
`.desktop` Exec ayrıştırma (`ProcUtil`); argüman bölme ve CLI sınıflandırma
(`ArgSplit`, `CliOptions`); autostart dosya biçimi; metin temizleme; engelleyici
filtresi, JSON biçimi ve async okuma (`StatusReader`); zamanlayıcı/durum makinesi
(`InhibitorController`, sahte backend ile — D-Bus'a çıkılmaz); pil duraklatma/devam politikası
(`BatteryGuard`, sahte backend ile);
IPC çerçevelemesi (`IpcServer`); TOML alt kümesi — bozuk girdi, kaçışlar, gidiş-dönüş
(`FlatToml`); ayar dosyaları — 0600, bozuk dosyaya yazmama, bilinmeyen anahtar, aralıklar
(`SettingsStore`); yol listesi ve künye ile birebirliği (`PathRegistry`).
`tests/install_roundtrip.sh` geçici bir HOME'da install → paths → uninstall
(çalışan GUI dahil), `--keep-data`, `--dry-run` ve veri sorusunu sınar; sonunda
uygulama adını taşıyan hiçbir dosya kalmamalı. Testler gerçek ev dizinine
dokunmaz: HOME ve XDG klasörleri geçici klasöre yönlenir.
`tests/cli_contract.sh` gerçek ikiliyle çıkış kodlarını ve sarılan komutun
yaşam döngüsünü sınar (logind yoksa atlanır; bitiş eylemi hiç kullanılmaz). CI (GitHub Actions)
Ubuntu 24.04 (Qt 6.4) ve güncel Ubuntu üzerinde derler, testleri ve dil
denetimini koşar.

## Çıkış kodları (CLI)

`0` başarı · `1` çalışma hatası (pencere yok, engelleme kurulamadı,
yıkıcı eylem başarısız) · `2` kullanım hatası (bilinmeyen komut/seçenek, eksik
değer, geçersiz süre/eylem, izlenen süreç yok) · `127` sarılan komut
başlatılamadı · komut sarmada uykusuz, sarılan komutun kendi koduyla çıkar;
komut sinyalle öldüyse kabuk kuralıyla `128+n` (SIGTERM → 143).

Komut sararken uykusuz'a bir süreçten (`kill`) gelen ilk SIGTERM/SIGINT komuta
aynen iletilir. Terminaldeki Ctrl+C iletilmez: çekirdek onu komuta zaten
gönderir, ikinci kopya birçok araçta "zorla kapat" demektir. İki durumda da
uykusuz komutun bitmesini bekleyip onun koduyla çıkar; ikinci sinyal komutu
zorla bitirir (SIGKILL, 137).

## Sürüm geçmişi

Bkz. `CHANGELOG.md`. Kod inceleme turlarının bulgu ve kanıtları `docs/AUDIT.md`'de.

## Lisans

MIT — bkz. `LICENSE`.

AppImage, Qt 6 kitaplıklarını (GNU LGPLv3) ve başka açık kaynak kitaplıkları
ayrı `.so` dosyaları olarak içerir: değiştirilmemiş Ubuntu kaynaklarından
derlenmişlerdir; linuxdeploy sembollerini ayıklar ve RUNPATH ayarlar.
İstenirse kendi derlemenizle değiştirilebilirler. Lisans metinleri, her
kitaplığın telif dosyası ve kaynak kodu teklifi AppImage'ın içinde,
`usr/share/doc/uykusuz/` altındadır (`./uykusuz-…AppImage --appimage-extract`
ile çıkarılır).
