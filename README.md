# Dokumentasi Program Benchmark 

Segmented Sieve untuk menghitung bilangan prima 2..N dengan `std::thread` (C++17, tanpa OpenMP).

## Kompilasi (sekali saja, satu .exe untuk semua laptop)

```
g++ -O2 -std=c++17 -pthread -o benchmark.exe benchmark.cpp
```

Jangan pakai `-march=native` (agar .exe jalan di semua laptop dengan instruksi yang sama).
Di Windows gunakan MinGW-w64 / MSYS2 dengan **posix threads** (pada varian `win32 threads`, `std::thread` tidak tersedia).

## Pemakaian

```
benchmark.exe <strategi> <threads> [N]
```

| Argumen  | Nilai                | Keterangan                          |
|----------|----------------------|-------------------------------------|
| strategi | `static` / `dynamic` | cara pembagian kerja                |
| threads  | `1`, `2`, `4`, `8`   | jumlah thread worker                |
| N        | bilangan bulat >= 2  | opsional, default 50000000          |

Output sukses (tepat 1 baris di stdout, exit code 0):

```
HASIL strategi=static threads=4 waktu_detik=1.234567 jumlah_prima=1234567 rentang=2-50000000
```

Argumen salah: pesan ke stderr, exit code 2. Kegagalan runtime (thread gagal dibuat / memori habis): pesan ke stderr, exit code 1.
Program dijalankan 1x per eksekusi; pengulangan dan warm-up dilakukan dari luar.

## Cara kerja

1. Prima dasar sampai floor(sqrt(N)) dihitung sekali **sebelum timer** (sama untuk kedua strategi).
2. Rentang 2..N dipecah menjadi segmen 1.000.000 angka berurutan. Pada tiap segmen, kelipatan setiap prima dasar `p` ditandai mulai dari `max(p*p, kelipatan p pertama >= awal segmen)`; angka yang tidak tertandai dihitung sebagai prima.
3. **static**: jumlah angka dibagi rata ke semua thread sejak awal (sisa pembagian diberikan satu per satu ke thread berindeks awal); tiap thread memproses blok miliknya sendiri, per segmen 1.000.000.
4. **dynamic**: semua thread mengambil nomor chunk berikutnya dari `std::atomic<uint64_t>` dengan `fetch_add` setiap selesai satu chunk, sampai chunk habis.
5. Hasil tiap thread disimpan di `vector<ThreadResult>` berindeks id thread (tiap elemen di-align 64 byte untuk menghindari false sharing), dijumlahkan setelah `join`. Tidak ada mutex.
6. Timer `std::chrono::steady_clock` mulai tepat sebelum thread pertama dibuat dan berhenti setelah semua `join`. Untuk `threads=1` tetap dibuat 1 thread worker, sehingga overhead pembuatan thread sebanding antar konfigurasi.

Pilihan desain lain: buffer segmen dialokasikan satu kali per thread dan dipakai ulang (tidak ada alokasi di dalam loop kerja); parsing argumen ketat (hanya digit, tanpa overflow); `isqrt` eksak tanpa galat floating point.

## Hasil validasi (di lingkungan pengembangan, Linux, g++ 13.3, 2 core)

- N=1.000.000: 8 kombinasi (2 strategi x 4 thread) semuanya menghasilkan **78.498** prima.
- N=50.000.000: 8 kombinasi semuanya menghasilkan **3.001.134** prima.
- Dicocokkan dengan perhitungan pembanding (sieve Python) untuk 17 nilai N, termasuk batas chunk (999.999, 1.000.000, 1.000.001, ...) dan N yang tidak habis dibagi jumlah thread: 136 kombinasi, 0 selisih.
- Kompilasi `-Wall -Wextra -Wpedantic` tanpa peringatan; ThreadSanitizer dan AddressSanitizer/UBSan tanpa temuan.
- Argumen tidak valid (strategi salah, thread 3/0, N kosong/negatif/non-angka/overflow, argumen berlebih) ditolak dengan exit code 2.

Log lengkap: `pilot_log.txt`. Catatan: waktu di log berasal dari lingkungan pengembangan, bukan laptop tim; waktu run 1 thread untuk laporan pilot harus diambil dari laptop masing-masing.