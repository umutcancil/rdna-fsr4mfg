# Kurulum ve Derleme Rehberi (Türkçe)

Bu proje **sıfır tescilli binary ve sıfır türetilmiş shader dağıtımı** prensibiyle tasarlanmıştır. Hazır yayınlanan `amd_fidelityfx_framegeneration_dx12.dll` (`~1.5 MB`) içinde **hiçbir AMD DLL'i, model ağırlığı veya türetilmiş shader yoktur**. Gerekli yerel shader paketleri (`rdna3_island.bin` ve `rdna2_shaders.bin`), tek tıkla çalışan `setup_shaders.bat` ile kullanıcının kendi bilgisayarında kendi yasal AMD FSR 4.0.2 DLL'inden üretilir.

> [!CAUTION]
> **Sadece Tek Oyunculu (Single-Player) Oyunlar İçindir — Anti-Cheat Uyarısı**: Bu proje DLL değişimi, DirectX 12 PSO/SwapChain hook'ları ve çalışma zamanı bellek yaması (runtime patch) kullanır. **EAC, BattlEye, Ricochet, Vanguard, VAC gibi Anti-Cheat koruyuculu çevrimiçi / çok oyunculu oyunlarda kesinlikle kullanmayın!** Hesabınız yasaklanabilir (ban).

---

## 1. Oyuncular İçin Hızlı Kurulum (Derleyici / `g++` Gerekmez!)

1. **`rdna3-rdna2-fsr4mfg-v1.4.3-release.zip`** dosyasını bilgisayarınızda bir klasöre çıkarın (ör. `C:\RDNA3-MLFG\`).
2. **İlk seferde sadece 1 kez — `setup_shaders.bat` dosyasını çalıştırın:**
   - Sisteminizdeki veya elinizdeki resmi AMD FSR **4.0.2** `amd_fidelityfx_framegeneration_dx12.dll` dosyasını otomatik bulur (veya yolunu sorar).
   - Microsoft'un açık kaynak `dxc.exe` aracını bulup (yoksa otomatik indirip) ~15 saniyede `rdna3_island.bin` + `rdna2_shaders.bin` shader paketlerini üretir.
   - Hem shader paketlerini hem de resmi FSR 4.0.2 çekirdeğini (`fsr402_core.dll`) `%LOCALAPPDATA%\RDNA3-MLFG\` önbelleğine kopyalar — bu sayede bu adımı bilgisayarınızda **yalnızca 1 kez** yapmanız tüm oyunlar için yeterlidir!
3. **Herhangi bir oyuna tek tıkla kurulum — `install_game.bat`:**
   - Oyun klasörünü doğrudan **`install_game.bat`** üzerine sürükleyip bırakın (veya çift tıklayıp oyun klasörünü seçin).
   - Kurucu oyun klasöründe (3 alt klasör derinliğine kadar) aşağıdaki tüm yapıları otomatik algılar, orijinal DLL'i `.dll.old` olarak yedekler ve doğru isimle proxy DLL'imizi kurar:
     - **Modüler FSR FG (`amd_fidelityfx_framegeneration_dx12.dll`)** — Sürümü `4.0.2`, `4.0.1` veya `3.1.x` olsa bile otomatik olarak önbellekteki FSR `4.0.2` MLFG'ye yükseltir.
     - **Tek DLL'li (Monolithic) FSR (`amd_fidelityfx_dx12.dll`)** — Upscaler isteklerini oyunun orijinal `amd_fidelityfx_dx12.dll.old` dosyasına yönlendirirken Frame Generation + SwapChain isteklerini FSR `4.0.2` MLFG + MFG motorumuza geçirir.
     - **FFX Loader (`amd_fidelityfx_loader_dx12.dll`)** — Yanına doğru FG proxy DLL'ini kurar.
   - Kaldırmak için: `powershell -ExecutionPolicy Bypass -File .\install_game.ps1 -GameDir "<oyun_klasörü>" -Uninstall`
4. Oyunu açın, ayarlardan **FSR Frame Generation**'ı aktif edin ve oyun içinde **`Home`** tuşuna basın.

### Manuel Kurulum (İsteğe Bağlı)
- **Ayrı FG DLL'li oyunlar:** Orijinal `amd_fidelityfx_framegeneration_dx12.dll` → `.dll.old` yapın; bizim `amd_fidelityfx_framegeneration_dx12.dll` ve `rdna3_mlfg.ini` dosyalarını yanına kopyalayın.
- **Tek DLL'li oyunlar (`amd_fidelityfx_dx12.dll`):** Orijinal `amd_fidelityfx_dx12.dll` → `amd_fidelityfx_dx12.dll.old` yapın; bizim `amd_fidelityfx_framegeneration_dx12.dll` dosyamızı **`amd_fidelityfx_dx12.dll`** adıyla ve `rdna3_mlfg.ini` ile birlikte oyun `.exe` klasörüne kopyalayın.

---

## 2. Oyun İçi Kısayollar

| Tuş | İşlev |
| :--- | :--- |
| **`Home`** | Dynamic MFG menüsünü aç / kapat (`DFG / 2X / 3X / 4X`, VRR Cap & DFG Target) |
| **`↑` / `↓`** | Menü satırı seç (`MODE` / `VRR CAP` / `DFG TARGET`) |
| **`←` / `→`** | Mod değiştir (`DFG / 2X / 3X / 4X`) veya manuel Hz / hedef FPS ayarla (`Shift` ile hızlı/ince adım) |
| **`Space` / `Enter`** | **`[X] AUTO`** / **`[ ] MANUEL`** tikini aç/kapat (VRR Hz veya DFG Hedef FPS) |
| **`0–9` / `Backspace`** | Manuel monitör Hz (`30–500`) veya manuel DFG hedef FPS (`40–500`) değerini doğrudan yaz |
| **`F12` / `F9` / `F10` / `F11`** | Doğrudan **`DFG`** / **`2×`** / **`3×`** / **`4×`** seçimi (`rdna3_mlfg.ini`'ye otomatik kaydedilir) |
| **`F8`** | Küçük durum rozetini aç / kapat |

---

## 3. Geliştiriciler İçin Kaynak Koddan Derleme

### Gereksinimler
- **Windows 10 / 11 (64-bit)**
- **MinGW-w64 / w64devkit** (`g++.exe` ve `windres.exe`)
- **DirectX Shader Compiler (`dxc.exe`)**

Dağıtılabilir ince DLL'i ve `tools_bin\` araçlarını derlemek için **hiçbir AMD dosyasına ihtiyaç yoktur**:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1
```

Canlı `720p` DX12 SwapChain (`2× / 3× / 4×`) testlerini de çalıştırmak için kendi resmi AMD FSR 4.0.2 DLL yolunuzu ekleyebilirsiniz:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 `
    -OrigDll "C:\resmi_amd_dll_yolu\amd_fidelityfx_framegeneration_dx12.dll" `
    -RunTests
```
