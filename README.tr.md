<p align="center"><img src="resources/uykusuz.svg" width="96" alt="Uykusuz simgesi"></p>

<h1 align="center">Uykusuz</h1>

<p align="center">Linux bilgisayarını istediğin süre boyunca uyanık tutar.<br>
Tepsi uygulaması ve komut satırı tek dosyada.</p>

<p align="center"><a href="README.md">English</a> · <b>Türkçe</b></p>

<p align="center">
  <img src="docs/images/main-tr.png" width="380" alt="Ana pencere: belirli süre uyanık tut">
  <img src="docs/images/settings-tr.png" width="380" alt="Ayarlar: pil, uygulamalar ve dil">
</p>

## Ne yapar?

- **Bilgisayarı uyanık tutar:** süresiz, bir süre, belirli bir saate kadar ya da
  bir program veya komut bitene kadar. İstersen ekran da açık kalır.
- **Kendiliğinden başlar:** listene eklediğin bir uygulama açıkken.
- **Süre dolunca** hiçbir şey yapmaz, uyutur, hazırda bekletir ya da kapatır.
  Varsayılan olarak iki dakika önce iptal edebileceğin bir uyarı verir.
- **Pili izler:** pile geçince ya da belirlediğin yüzdenin altında durur veya
  bekler; prize takınca devam edebilir.
- **Uykuyu neyin engellediğini gösterir,** başka programlar dahil.
- **Dilleri:** Türkçe, İngilizce ve Macarca.

Telemetri ve hesap yok. Tek ağ erişimi, GitHub'da yeni sürüm olup olmadığına bakan
isteğe bağlı denetimdir; başta kapalıdır ve hiçbir şey kurmaz.

## Gerekenler

- systemd kullanan 64 bit (x86_64) Linux ve **glibc 2.43 ya da yenisi**, örneğin
  Ubuntu veya Kubuntu 26.04. Ubuntu 24.04 ve Debian 12 gibi eski sistemlerde
  çalışmaz.
- `fusermount3` (`fuse3` paketi). Çoğu masaüstünde zaten kuruludur.

Kubuntu 26.04'te (KDE Plasma, Wayland) denendi. Ubuntu 26.10'da yalnız kurma,
kaldırma ve komut satırı, masaüstü olmadan denendi. Yeterince yeni öteki
dağıtımlarda çalışması beklenir ama denenmedi.

## Kurulum

[Son sürüm](https://github.com/yfthcn/uykusuz/releases/latest) sayfasından
`.AppImage` ve `SHA256SUMS` dosyalarını indir, o klasörde terminal aç ve çalıştır:

```bash
sha256sum -c SHA256SUMS
chmod +x uykusuz-*-linux-x86_64.AppImage
./uykusuz-*-linux-x86_64.AppImage install
```

Uykusuz artık uygulama menünde. Yalnız senin kullanıcına kurulur, `sudo` istemez.

**Güncelleme:** klasördeki eski `.AppImage` ve `SHA256SUMS` dosyalarını sil,
yenilerini indir ve aynı üç komutu çalıştır.

<details>
<summary>İmzayı doğrula (isteğe bağlı)</summary>

`SHA256SUMS.sig` dosyasını da indir. İkinci komut `Good "file" signature for
kaktusdev` yazmalı.

```bash
curl -fsSLO https://raw.githubusercontent.com/yfthcn/uykusuz/main/docs/allowed_signers
ssh-keygen -Y verify -f allowed_signers -I kaktusdev -n file -s SHA256SUMS.sig < SHA256SUMS
```

</details>

<details>
<summary>FUSE yoksa</summary>

```bash
TMPDIR="$(mktemp -d)" APPIMAGE_EXTRACT_AND_RUN=1 ./uykusuz-*-linux-x86_64.AppImage install
```

</details>

## Kullanım

Uykusuz'u menüden aç, ne kadar süreceğini seç ve **Başlat**'a bas. Sistem
tepsisinde durur; hızlı seçenekler için simgesine sağ tıkla.

Terminalde:

```bash
uykusuz run                          # Ctrl+C'ye kadar
uykusuz run --for 2h                 # 2 saat (en çok 30 gün)
uykusuz run --until 08:30            # 08:30'a kadar
uykusuz run --for 90m --screen       # ekran da açık kalsın
uykusuz run --for 1h --end suspend   # sonra uyut
uykusuz run --name rsync             # rsync bitene kadar
uykusuz run -- ./yedekle.sh          # bu komut çalıştığı sürece
uykusuz run --end poweroff -- ./yedekle.sh   # sonra bilgisayarı kapat
uykusuz status                       # şu an uykuyu ne engelliyor
uykusuz toggle                       # açık uygulamayı başlat/durdur; kısayola bağla
```

`uykusuz help` ve `man uykusuz` betikler için çıkış kodları dahil her şeyi anlatır.

**Kapağı kapatmak** sistem ayarına uyar. Kapak kapalıyken uyanık kalmak için
`systemd-inhibit --what=handle-lid-switch uykusuz run` çalıştır.

## Kaldırma

```bash
uykusuz uninstall               # ayarların da silinsin mi diye sorar
uykusuz uninstall --dry-run     # yalnız neyin silineceğini gösterir
uykusuz uninstall --keep-data   # ayarların kalır
```

Uygulamada **Ayarlar → Kaldır…** da aynı işi yapar. `uykusuz paths` uygulamanın
yazdığı bütün dosyaları listeler.

## Yardım ve katkı

- **Bir şey bozuksa:** [hata bildir](https://github.com/yfthcn/uykusuz/issues/new/choose).
- **Fikir ve sorular:** [Discussions](https://github.com/yfthcn/uykusuz/discussions).
- **Güvenlik açıkları:** gizli olarak bildir, bkz. [SECURITY.md](SECURITY.md).
- **Derleme, test, çeviri:** [CONTRIBUTING.md](CONTRIBUTING.md) (İngilizce).

## Lisans

Copyright © 2026 [kaktusdev](https://kaktusdev.net)

Uykusuz özgür yazılımdır: Free Software Foundation'ın yayımladığı
[GNU Genel Kamu Lisansı](LICENSE)'nın 3. sürümü ya da (senin seçimine göre) daha
yeni bir sürümü altında dağıtabilir ve değiştirebilirsin. **Hiçbir garantisi
yoktur.** Geçerli olan, `LICENSE` dosyasındaki İngilizce metindir.

AppImage, Qt 6'yı (LGPL-3.0) ve başka açık kaynak kitaplıkları da içerir.
Lisansları, telif bildirimleri ve kaynak adresleri paketin içinde,
`usr/share/doc/uykusuz/` altındadır; `./uykusuz-*.AppImage --appimage-extract` ile
çıkarılır.
