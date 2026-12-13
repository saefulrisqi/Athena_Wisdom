# === PENGATURAN ===
$pakaiKoma = $false   # Ubah ke $true jika Google Sheets memakai koma (0,045) bukan titik (0.045)
$jedaDetik = 2        # Jeda antar-run agar suhu CPU stabil

# === PERSIAPAN ===
$exePath = (Resolve-Path ".\benchmark.exe").Path
$logicalCores = (Get-CimInstance Win32_Processor).NumberOfLogicalProcessors
$hasilMap = @{}

$urutanAcak = @(
    @{s="static"; t=1}, @{s="static"; t=2}, @{s="static"; t=4}, @{s="static"; t=8},
    @{s="dynamic"; t=1}, @{s="dynamic"; t=2}, @{s="dynamic"; t=4}, @{s="dynamic"; t=8}
) | Get-Random -Count 8

Write-Host "Memulai pengujian Laptop B (Logical Processors: $logicalCores)..." -ForegroundColor Cyan

foreach ($cfg in $urutanAcak) {
    $s = $cfg.s
    $t = $cfg.t
    Write-Host "`n>> Menguji: strategi=$s | threads=$t (1x Warm-up + 5x Rep)" -ForegroundColor Cyan

    # 1. Warm-up 1x (tidak dicatat)
    & $exePath $s $t | Out-Null
    Start-Sleep -Seconds $jedaDetik

    $listWaktu = @()
    $listCpu   = @()
    $primaVal  = ""

    # 2. Pengukuran resmi 5x (Rep 1 - Rep 5)
    for ($rep = 1; $rep -le 5; $rep++) {
        $psi = [System.Diagnostics.ProcessStartInfo]::new()
        $psi.FileName = $exePath
        $psi.Arguments = "$s $t"
        $psi.UseShellExecute = $false
        $psi.RedirectStandardOutput = $true
        $psi.CreateNoWindow = $true

        $proc = [System.Diagnostics.Process]::new()
        $proc.StartInfo = $psi

        $sw = [System.Diagnostics.Stopwatch]::StartNew()
        [void]$proc.Start()
        $stdout = $proc.StandardOutput.ReadToEnd().Trim()
        $proc.WaitForExit()
        $sw.Stop()

        $cpuSec  = $proc.TotalProcessorTime.TotalSeconds
        $wallSec = $sw.Elapsed.TotalSeconds
        $proc.Dispose()

        if ($stdout -match 'waktu_detik=([0-9.]+)\s+jumlah_prima=(\d+)') {
            $waktu = $matches[1]
            $primaVal = $matches[2]
        } else {
            Write-Error "Output tidak valid: $stdout"
            exit 1
        }

        $rawCpu = if ($wallSec -gt 0) { ($cpuSec / $wallSec) / $logicalCores * 100 } else { 0 }
        $cpuPct = [math]::Round([math]::Min(100, [math]::Max(0, $rawCpu)), 1).ToString([System.Globalization.CultureInfo]::InvariantCulture)

        if ($pakaiKoma) {
            $waktu = $waktu.Replace('.', ',')
            $cpuPct = $cpuPct.Replace('.', ',')
        }

        $listWaktu += $waktu
        $listCpu   += $cpuPct

        Write-Host "   Rep $rep -> Waktu: ${waktu}s | CPU: ${cpuPct}% | Prima: $primaVal"
        Start-Sleep -Seconds $jedaDetik
    }

    $hasilMap["$s-$t"] = @{
        Waktu = ($listWaktu -join "`t")
        Cpu   = ($listCpu -join "`t")
        Prima = $primaVal
    }
}

# === SUSUN OUTPUT SESUAI URUTAN BARIS SPREADSHEET ===
$urutanTabel = @(
    @{s="static"; t=1}, @{s="static"; t=2}, @{s="static"; t=4}, @{s="static"; t=8},
    @{s="dynamic"; t=1}, @{s="dynamic"; t=2}, @{s="dynamic"; t=4}, @{s="dynamic"; t=8}
)

$outFile = "siap_paste_laptop_B.txt"
"=== HASIL LAPTOP B (SIAP COPY-PASTE KE GOOGLE SHEETS) ===" | Out-File -Encoding utf8 $outFile

"`n--- [BLOK 1] WAKTU EKSEKUSI (Copy 8 baris di bawah -> Paste di Kolom D baris pertama Laptop B) ---" | Out-File -Append -Encoding utf8 $outFile
foreach ($row in $urutanTabel) {
    $hasilMap["$($row.s)-$($row.t)"].Waktu | Out-File -Append -Encoding utf8 $outFile
}

"`n--- [BLOK 2] CPU UTILIZATION % (Copy 8 baris di bawah -> Paste di Kolom L baris pertama Laptop B) ---" | Out-File -Append -Encoding utf8 $outFile
foreach ($row in $urutanTabel) {
    $hasilMap["$($row.s)-$($row.t)"].Cpu | Out-File -Append -Encoding utf8 $outFile
}

"`n--- [BLOK 3] JUMLAH PRIMA (Copy 8 baris di bawah -> Paste di Kolom R baris pertama Laptop B) ---" | Out-File -Append -Encoding utf8 $outFile
foreach ($row in $urutanTabel) {
    $hasilMap["$($row.s)-$($row.t)"].Prima | Out-File -Append -Encoding utf8 $outFile
}

Write-Host "`nSELESAI! Membuka file $outFile..." -ForegroundColor Green
notepad.exe $outFile