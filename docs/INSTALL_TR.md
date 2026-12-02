# RDNA 4 / RDNA 3 (3.5) / RDNA 2 FSR 4.0.2 MLFG + MFG — Kurulum ve Derleme Rehberi (Türkçe)

Bu proje **AMD RDNA 4** (`RX 9060 / 9070 / 9070 XT` — doğal FP8 WMMA, sadece MFG katmanı; *gerçek donanımda henüz test edilmedi*), **AMD RDNA 3 / 3.5** (`RX 7000`, ROG Ally `780M / 890M / 8060S` — donanımsal FP16 WMMA) ve **AMD RDNA 2** (`RX 6000` — saf SM 6.6 Software-WMMA, `fifo=2` Hibrit Pacer + G0 Telafisi) kartlarında **FSR 4.0.2 MLFG + Multi-Frame Generation (`DFG / 2× / 3× / 4× / 5× / 6×`)** çalıştırır. *(Canlı oyun testleri `RX 7800 XT`, `RX 6800` ve `RX 6700 XT` üzerinde doğrulanmıştır.)*

**Sıfır tescilli binary ve sıfır türetilmiş shader dağıtımı** prensibiyle tasarlanmıştır: hazır yayınlanan `amd_fidelityfx_framegeneration_dx12.dll` (`~2.2 MB`) içinde **hiçbir AMD DLL'i, model ağırlığı veya türetilmiş shader yoktur**. RDNA 4'te hiçbir yerel shader paketine bile gerek yoktur; RDNA 3/3.5 ve RDNA 2 için gereken yerel shader paketleri (`rdna3_island.bin` ve `rdna2_shaders.bin`) tek tıkla çalışan `setup_shaders.bat` ile kullanıcının kendi bilgisayarında kendi yasal AMD FSR 4.0.2 DLL'inden üretilir.

> [!CAUTION]
> **Sadece Tek Oyunculu (Single-Player) Oyunlar İçindir — Anti-Cheat Uyarısı**: Bu proje DLL değişimi, DirectX 12 PSO/SwapChain hook'ları ve çalışma zamanı bellek yaması (runtime patch) kullanır. **EAC, BattlEye, Ricochet, Vanguard, VAC gibi Anti-Cheat koruyuculu çevrimiçi / çok oyunculu oyunlarda kesinlikle kullanmayın!** Hesabınız yasaklanabilir (ban).

---

## 1. Oyuncular İçin Hızlı Kurulum (Derleyici / `g++` Gerekmez!)

1. **`rdna-fsr4-mfg-v1.5.4-release.zip`** dosyasını bilgisayarınızda bir klasöre çıkarın (ör. `C:\RDNA-MLFG\`).
2. Doğrudan **`install_game.bat`** dosyasına çift tıklayın (veya oyun klasörünü üzerine sürükleyip bırakın):
   - **Adım 1/2 (Bilgisayarda tek seferlik otomatik kurulum):** GPU neslinizi ve `%LOCALAPPDATA%\RDNA3-MLFG\` önbelleğini kontrol eder.
     - **RDNA 4 (`RX 9000`):** Yerel shader derlemesini otomatik atlar; yalnızca eski FSR `3.1.x / 4.0.1` oyunları için gerekiyorsa `fsr402_core.dll`'i önbelleğe alır.
     - **RDNA 3 / 3.5 & RDNA 2:** Steam, Epic Games, GOG, XboxGames ve İndirilenler / Masaüstü (`.dll` + AMD SDK `.zip`) klasörlerinde resmi AMD FSR **4.0.2** (`~28.3 MB`) DLL'i otomatik arar. Bulamazsa net bir uyarı penceresi açarak bilgisayardan `.dll` / AMD SDK `.zip` seçmenizi veya tarayıcıda resmi **AMD FidelityFX SDK** sayfasını açmanızı sağlar; ardından yerel shader paketlerini otomatik derler. *(İsterseniz `setup_shaders.bat`'ı manuel de çalıştırabilirsiniz.)*
   - **Adım 2/2 (Oyun kurulumu):** Global önbellek hazır olduğunda oyun klasörünü seçtirir, orijinal DLL'i `.dll.old` olarak yedekler ve doğru isimle proxy DLL'imizi kurar:
     - **Modüler FSR FG (`amd_fidelityfx_framegeneration_dx12.dll`)** — Sürümü `4.0.2`, `4.0.1` veya `3.1.x` olsa bile otomatik olarak önbellekteki FSR `4.0.2` MLFG'ye yükseltir.
     - **Tek DLL'li (Monolithic) FSR (`amd_fidelityfx_dx12.dll`)** — Upscaler isteklerini oyunun orijinal `amd_fidelityfx_dx12.dll.old` dosyasına yönlendirirken Frame Generation + SwapChain isteklerini FSR `4.0.2` MLFG + MFG motorumuza geçirir.
     - **FFX Loader (`amd_fidelityfx_loader_dx12.dll`)** — Yanına doğru FG proxy DLL'ini kurar.
   - Kaldırmak için: `powershell -ExecutionPolicy Bypass -File .\install_game.ps1 -GameDir "<oyun_klasörü>" -Uninstall`
3. Oyunu açın, ayarlardan **FSR Frame Generation**'ı aktif edin ve oyun içinde **`Home`** tuşuna basarak `DFG / 2×–6×`, `VRR CAP` (`AUTO / OFF / MAN`) veya RDNA 2 kartlarda sağ üstteki **`NATIVE / BALANCED / FAST`** profil butonunu kullanın (profil değişikliği oyunu yeniden başlattığınızda aktif olur).

### RDNA 2 Profil Seçenekleri (`v1.5.4`)
RDNA 3 ve RDNA 4 kartlarda varsayılan **`NATIVE`** donanım modu kullanılır. **RDNA 2 (RX 6000)** kartlarda `[Home]` menüsünün sağ üstündeki butondan (`↑` ile çıkıp `Enter/Space/←/→` veya fare sol tık) veya `rdna3_mlfg.ini` içindeki `RDNA2Int8` ayarından 3 profil arasında geçebilirsiniz:
- **`NATIVE` (`RDNA2Int8=0`, Varsayılan):** Deterministik FP16 SW-WMMA (`0` INT8 / `93` FP16 geçiş; RX 7800 XT'de RDNA 3 HW referansına karşı `49.3 dB` SDR / `48.8 dB` HDR). RX 6800 1440p (*Cyberpunk 2077*, `v1.5.4-preview`): **`7.17 ms`** (2×) · `DFG AUTO`: **`211.2 FPS`** (`107.9` 1% Low, `0.34 ms` jitter).
- **`BALANCED` (`RDNA2Int8=1`, Önerilen):** Dinamik INT8 DP4A (`19` Dinamik INT8 / `74` FP16 geçiş; `NATIVE`'e karşı `41.3 dB` SDR / `42.2 dB` Night / `39.1 dB` HDR 1000-nit). RX 6800 1440p (`v1.5.4-preview`): **`5.76 ms`** (2×, **`-%19.7`**) · `DFG AUTO`: **`219.2 FPS`** (**`137.6` 1% Low**, `0.30 ms` jitter).
- **`FAST` (`RDNA2Int8=2`):** Hibrit Statik + Dinamik INT8 DP4A (`49` Statik + `6` Dinamik INT8 / `35` FP16 / `3` no-op; `NATIVE`'e karşı `30.1 dB` SDR / `33.2 dB` Night / `33.8 dB` HDR). RX 6800 1440p (`v1.5.4-preview`): **`4.40 ms`** (2×, **`-%38.6` / `1.63×`**) · `DFG AUTO`: **`218.3 FPS`** (`127.7` 1% Low, `0.35 ms` jitter; `4×` `4.50–4.56 ms`).

**Önerilen RDNA 2 profili:** Çoğu RDNA 2 kullanıcısı için en iyi kalite/hız dengesini sunan **`BALANCED`** önerilir (`NATIVE`'e çok yakın `39–42 dB` kalite, `-%20` MLFG yükü, en yüksek `1% Low` ve en düşük `0.30 ms` jitter). Yüksek Hz (`180–240 Hz`), `4×–6×` modlar veya RX 6600–6700 XT kartlarda maksimum GPU nefes alanı (`-%39` yük, `1.63×` hız) için **`FAST`**; saf FP16 referans kalite için **`NATIVE`** tercih edebilirsiniz.

> [!NOTE]
> Yukarıdaki 3 modlu RX 6800 karşılaştırma sonuçları **ilk önizleme (`v1.5.4-preview`)** sürümünde alınmıştır. **`v1.5.4` Kararlı sürümde** `FAST` profili hibrit Statik + Dinamik INT8 yapısına yükseltilerek görsel kalitesi ciddi biçimde artırılmıştır (**`+18.2 dB` HDR Softmax**, **`+5.4 dB` FastMotion**, sıfır Night NaN) ve hızı neredeyse aynı seviyede (`4.36 ms` 2× / `4.98 ms` 4×) korunmuştur. **`v1.5.4` Kararlı sürüme ait güncel RX 6800 logları yakında paylaşılacaktır.**

### Manuel Kurulum (İsteğe Bağlı)
- **Ayrı FG DLL'li oyunlar:** Orijinal `amd_fidelityfx_framegeneration_dx12.dll` → `.dll.old` yapın; bizim `amd_fidelityfx_framegeneration_dx12.dll` ve `rdna3_mlfg.ini` dosyalarını yanına kopyalayın.
- **Tek DLL'li oyunlar (`amd_fidelityfx_dx12.dll`):** Orijinal `amd_fidelityfx_dx12.dll` → `amd_fidelityfx_dx12.dll.old` yapın; bizim `amd_fidelityfx_framegeneration_dx12.dll` dosyamızı **`amd_fidelityfx_dx12.dll`** adıyla ve `rdna3_mlfg.ini` ile birlikte oyun `.exe` klasörüne kopyalayın.

---

## 2. Oyun İçi Kısayollar

| Tuş | İşlev |
| :--- | :--- |
| **`Home`** | Dynamic MFG menüsünü aç / kapat (`DFG / 2X / 3X / 4X / 5X / 6X`, VRR Cap & DFG Target) |
| **`↑` / `↓`** | Menü satırı seç (`MODE` / `VRR CAP` / `DFG TARGET` / sağ alt `COLLECT LOG` / sağ üst `NATIVE · BALANCED · FAST` profil butonu) |
| **`←` / `→`** | Mod değiştir (`DFG / 2X–6X`), RDNA 2 profil değiştir (`NATIVE / BALANCED / FAST`) veya manuel Hz / hedef FPS ayarla (`Shift` ile hızlı/ince adım) |
| **`Space` / `Enter` / Sol Tık** | **`VRR CAP`** (`AUTO → OFF → MANUEL`), **`DFG TARGET`** (`AUTO ↔ MANUEL`), **`COLLECT LOG [ENTER]`** veya sağ üst profil butonunu görüntüle / değiştir (RDNA 2'de `RDNA2Int8`'i kaydeder ve yeniden başlatma uyarısı gösterir) |
| **`1–6` / `0–9` / `Backspace`** | `MODE` satırında `1–6` ile anında `DFG / 2×–6×` seç veya manuel Hz (`30–600`) / DFG hedef FPS (`40–600`) yaz |
| **`F12` / `F9–F11` / `Shift+F10–F11`** | Doğrudan hızlı geçiş: **`F12`**=`DFG`, **`F9`**=`2×`, **`F10`**=`3×`, **`F11`**=`4×`, **`Shift+F10`**=`5×`, **`Shift+F11`**=`6×` (`rdna3_mlfg.ini`'ye kaydedilir) |
| **`F8`** | Küçük durum rozetini aç / kapat |
| **`F7`** | Canlı çoklu-mod benchmark kaydını başlat / durdur (`rdna_mlfg_bench_<tarih>.csv` ve `_report.txt` dosyalarını hem oyun `.exe` klasörüne hem de `%LOCALAPPDATA%\RDNA3-MLFG\` altına kaydeder) |

### Overlay Mod Renkleri (`[Home]`)

| Mod | Renk | Hex Kodu |
| :--- | :--- | :--- |
| **`DFG`** | Mor / Eflatun | `#C266FA` |
| **`2×`** | Açık Mavi / Camgöbeği | `#33B8FA` |
| **`3×`** | Zümrüt Yeşili | `#2EE694` |
| **`4×`** | Turuncu / Amber | `#FAAD2E` |
| **`5×`** | Mercan Kırmızısı | `#FA5C3D` |
| **`6×`** | Fuşya / Pembe | `#FA389E` |

> Renk yardımcı ipucudur, asıl bilgi yazıdır (`NATIVE (RDNA4 FP8)` / `NATIVE (RDNA3 FP16)` / `NATIVE (SW-WMMA)` / `BALANCED (INT8 DYN)` / `FAST (INT8 STATIC)`).

---

## 3. Gizlilik, Telemetri ve VirusTotal Doğrulama

- **Neler ölçülür:** Yalnızca yerel FPS, base/output frametime, jitter, GPU adı ve Vendor/Device ID, GPU kullanım %, VRAM kullanımı/bütçesi, DX12 `ID3D12QueryHeap` MLFG GPU süresi (ms), sürücü/Windows/CPU/RAM bilgisi ve çözünürlük/ekran/oyun grafik ayarı özeti.
- **Tamamen yerel:** Loglar (`rdna_mlfg.log`), otomatik özet raporlar (`rdna_mlfg_benchmark_report.txt`), `[F7]` CSV kayıtları ve `COLLECT LOG` dosyaları yalnızca yerel diskte kalır; hiçbir veri ağ üzerinden dışarı gönderilmez.
- **Kapatma seçenekleri (`rdna3_mlfg.ini`):** `Telemetry=0` ile tüm metrik toplama, oturum raporu, `[F7]` CSV kaydı ve `COLLECT LOG`; `GpuTimestamps=0` ile `ID3D12QueryHeap` / `ResolveQueryData` donanım zaman damgaları tamamen devre dışı bırakılabilir.
- **SHA-256 ve VirusTotal:** Release dosyalarını PowerShell'de `Get-FileHash -Algorithm SHA256 .\amd_fidelityfx_framegeneration_dx12.dll` komutuyla doğrulayabilir; her sürümün güncel SHA-256 özetlerine ve VirusTotal rapor linklerine [Releases sayfasından](https://github.com/versodv/rdna-fsr4mfg/releases) ([`v1.5.4` Kararlı](https://github.com/versodv/rdna-fsr4mfg/releases/tag/v1.5.4) · [`v1.5.3`](https://github.com/versodv/rdna-fsr4mfg/releases/tag/v1.5.3)) ulaşabilirsiniz.
  - *Not:* İmzalanmamış Windows proxy DLL'leri ve kurulum araçları arşivlerde zaman zaman tekil sezgisel (heuristic) yanlış pozitif uyarısı verebilir; emin olmak için doğrudan `scripts/build.ps1` ile kaynak koddan derleyebilirsiniz.

---

## 4. Geliştiriciler İçin Kaynak Koddan Derleme

### Gereksinimler
- **Windows 10 / 11 (64-bit)**
- **MinGW-w64 / w64devkit** (`g++.exe` ve `windres.exe`)
- **DirectX Shader Compiler (`dxc.exe`)**

Dağıtılabilir ince DLL'i ve `tools_bin\` araçlarını derlemek için **hiçbir AMD dosyasına ihtiyaç yoktur**:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1
```

Canlı `720p` DX12 SwapChain (`DFG / 2×–6×`) testlerini de çalıştırmak için kendi resmi AMD FSR 4.0.2 DLL yolunuzu ekleyebilirsiniz:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 `
    -OrigDll "C:\resmi_amd_dll_yolu\amd_fidelityfx_framegeneration_dx12.dll" `
    -RunTests
```
