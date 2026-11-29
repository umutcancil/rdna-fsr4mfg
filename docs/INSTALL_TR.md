# Kurulum ve Derleme Rehberi (Türkçe)

Bu depo **sıfır tescilli binary (Zero Proprietary Binaries / User-Supplied Core DLL)** prensibiyle tasarlanmıştır. Hiçbir tescilli AMD `.dll` dosyası, model ağırlığı veya türetilmiş shader blob'u barındırmaz; tüm shader paketleri `scripts/build.ps1` ile yalnızca kendi bilgisayarınızda yerelde üretilir.

> [!CAUTION]
> **Sadece Tek Oyunculu (Single-Player) Oyunlar İçindir — Anti-Cheat Uyarısı**: Bu proje DLL değişimi, DirectX 12 PSO/SwapChain hook'ları ve çalışma zamanı bellek yaması (runtime patch) kullanır. **EAC, BattlEye, Ricochet, Vanguard, VAC gibi Anti-Cheat koruyuculu çevrimiçi / çok oyunculu oyunlarda kesinlikle kullanmayın!** Hesabınız yasaklanabilir (ban).

---

## 1. Kaynak Koddan Tek Komutla Derleme

### Gereksinimler
- **Windows 10 / 11 (64-bit)**
- **MinGW-w64 / w64devkit** (`g++.exe` ve `windres.exe`)
- **DirectX Shader Compiler (`dxc.exe`)** (Windows SDK veya Microsoft DXC sürümü)
- Kendi yasal kopyanız olan resmi **AMD FidelityFX FSR 4.0.2** `amd_fidelityfx_framegeneration_dx12.dll` dosyası

### Derleme Komutu
PowerShell'de proje kök klasöründen çalıştırın:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 `
    -OrigDll "C:\resmi_amd_dll_yolu\amd_fidelityfx_framegeneration_dx12.dll" `
    -RunTests
```

Bu komut sırasıyla:
1. `tools/` altındaki tüm shader transpiler ve generator araçlarını derler.
2. Verdiğiniz resmi FSR 4.0.2 DLL'inden `mlfi_4k_*` shader'larını çıkarıp RDNA 3 FP16 WMMA ve RDNA 2 Pure SM 6.6 paketlerini üretir.
3. Multi-Frame Generation (`2× / 3× / 4×`) parametrik `pass190` shader'larını ve `Home` DX12 overlay shader'ını derler.
4. `dist\amd_fidelityfx_framegeneration_dx12.dll` (thin wrapper) dosyasını oluşturur ve hafif `720p` DX12 SwapChain doğrulama testlerini (`2× / 3× / 4×`) çalıştırır.

---

## 2. Oyuna Kurulum

1. Oyunun `amd_fidelityfx_framegeneration_dx12.dll` dosyasının bulunduğu klasörü açın (ör. `bin64\`).
2. Resmi AMD FSR 4.0.2 DLL dosyasını aynı klasöre şu isimle kopyalayın:
   ```text
   amd_fidelityfx_framegeneration_dx12_orig.dll
   ```
3. Derlediğiniz `dist\amd_fidelityfx_framegeneration_dx12.dll` ve `dist\rdna3_mlfg.ini` dosyalarını aynı klasöre kopyalayın.
4. Oyunu açıp grafik ayarlarından **FSR Frame Generation**'ı aktif edin.

---

## 3. Oyun İçi Kısayollar

| Tuş | İşlev |
| :--- | :--- |
| **`Home`** | Multi-Frame Generation menüsünü aç / kapat |
| **`←` / `→`** veya **`2` / `3` / `4`** | Menü açıkken canlı `2× / 3× / 4×` geçişi |
| **`F9` / `F10` / `F11`** | Doğrudan `2×` / `3×` / `4×` mod seçimi (`rdna3_mlfg.ini` içine otomatik kaydedilir) |
| **`F8`** | Küçük durum rozetini aç / kapat |

---

## 4. `rdna3_mlfg.ini` Ayarları

- `FrameGenMultiplier=2` (`2`, `3` veya `4`)
- `AutoVrrCap=1` (Monitör yenileme hızının `%96.5`'ine göre otomatik VRR uyumlu taban FPS sınırlaması)
- `TargetBaseFps=0` (İsteğe bağlı manuel taban FPS limiti)
- `EnablePacingStats=0` (`1` yapılırsa `rdna3_mlfg_pacing.csv` ve frame pacing istatistikleri kaydedilir)
- `ForceRDNA2=0` (RDNA 3 kartta RDNA 2 SM 6.6 motorunu test etmek için `1` yapılabilir)
