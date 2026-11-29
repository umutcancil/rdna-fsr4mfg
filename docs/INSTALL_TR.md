# Kurulum ve Derleme Rehberi (Türkçe)

Bu proje **sıfır tescilli binary ve sıfır türetilmiş shader dağıtımı** prensibiyle tasarlanmıştır. Hazır yayınlanan `amd_fidelityfx_framegeneration_dx12.dll` (`~1.5 MB`) içinde **hiçbir AMD DLL'i, model ağırlığı veya türetilmiş shader yoktur**. Gerekli yerel shader paketleri (`rdna3_island.bin` ve `rdna2_shaders.bin`), tek tıkla çalışan `setup_shaders.bat` ile kullanıcının kendi bilgisayarında kendi yasal AMD FSR 4.0.2 DLL'inden üretilir.

> [!CAUTION]
> **Sadece Tek Oyunculu (Single-Player) Oyunlar İçindir — Anti-Cheat Uyarısı**: Bu proje DLL değişimi, DirectX 12 PSO/SwapChain hook'ları ve çalışma zamanı bellek yaması (runtime patch) kullanır. **EAC, BattlEye, Ricochet, Vanguard, VAC gibi Anti-Cheat koruyuculu çevrimiçi / çok oyunculu oyunlarda kesinlikle kullanmayın!** Hesabınız yasaklanabilir (ban).

---

## 1. Oyuncular İçin Hızlı Kurulum (Derleyici / `g++` Gerekmez!)

1. **GitHub Releases** sayfasından en son **`rdna3-rdna2-fsr4mfg-v1.3.0-release.zip`** dosyasını indirin.
2. Oyunun `amd_fidelityfx_framegeneration_dx12.dll` dosyasının bulunduğu klasörü açın (ör. `bin64\`) ve elinizdeki resmi AMD FSR 4.0.2 DLL'inin sonuna `.old` ekleyin:
   ```text
   amd_fidelityfx_framegeneration_dx12.dll  -->  amd_fidelityfx_framegeneration_dx12.dll.old
   ```
   *(Not: Eski `amd_fidelityfx_framegeneration_dx12_orig.dll` adlandırması da desteklenir.)*
3. İndirdiğiniz ZIP içindeki tüm dosyaları (`amd_fidelityfx_framegeneration_dx12.dll`, `rdna3_mlfg.ini`, `setup_shaders.bat`, `setup_shaders.ps1` ve `tools_bin\` klasörü) aynı klasöre çıkarın.
4. **`setup_shaders.bat`** dosyasına bir kez **çift tıklayın**:
   - Sisteminizde Microsoft'un açık kaynak `dxc.exe` aracı yoksa otomatik indirir ve ~15 saniyede kendi bilgisayarınızda `rdna3_island.bin` + `rdna2_shaders.bin` paketlerini oluşturur.
   - Paketler ayrıca `%LOCALAPPDATA%\RDNA3-MLFG\` içine önbelleklenir — yani `setup_shaders.bat` aracını bilgisayarınızda **sadece 1 kez** çalıştırmanız tüm oyunlar için yeterlidir!
5. Oyunu açın, ayarlardan **FSR Frame Generation**'ı aktif edin ve oyun içinde **`Home`** tuşuna basın.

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
