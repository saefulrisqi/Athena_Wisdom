// Benchmark Segmented Sieve (bilangan prima 2..N) dengan std::thread.
//
// Pemakaian : benchmark.exe <strategi> <threads> [N]
//   strategi : static | dynamic
//   threads  : 1 | 2 | 4 | 8
//   N        : opsional, default 50.000.000
//
// Kompilasi : g++ -O2 -std=c++17 -pthread -o benchmark.exe benchmark.cpp
//
// Output sukses (tepat 1 baris di stdout):
//   HASIL strategi=static threads=4 waktu_detik=1.234567 jumlah_prima=1234567 rentang=2-50000000
// Pesan kesalahan ditulis ke stderr, exit code != 0.

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr std::uint64_t kChunk = 1'000'000;      // ukuran segmen/chunk
constexpr std::uint64_t kDefaultN = 50'000'000;  // N default
constexpr std::uint64_t kRangeStart = 2;         // rentang selalu mulai dari 2

enum class Strategy { Static, Dynamic };

// Hasil per thread. alignas(64) agar tiap elemen berada di cache line sendiri
// (menghindari false sharing antar thread saat menulis hasil).
struct alignas(64) ThreadResult {
    std::uint64_t count = 0;
    bool failed = false;
};

// Akar kuadrat bulat (floor) yang eksak, tanpa risiko galat floating point.
std::uint64_t isqrt(std::uint64_t n) {
    std::uint64_t r = static_cast<std::uint64_t>(std::sqrt(static_cast<long double>(n)));
    while (r * r > n) --r;
    while ((r + 1) * (r + 1) <= n) ++r;
    return r;
}

// Bilangan prima dasar sampai `limit` (sieve biasa). Dihitung sekali, di luar timer.
std::vector<std::uint32_t> base_primes(std::uint64_t limit) {
    std::vector<std::uint32_t> primes;
    if (limit < 2) return primes;
    std::vector<std::uint8_t> composite(limit + 1, 0);
    for (std::uint64_t i = 2; i <= limit; ++i) {
        if (!composite[i]) {
            primes.push_back(static_cast<std::uint32_t>(i));
            for (std::uint64_t j = i * i; j <= limit; j += i) composite[j] = 1;
        }
    }
    return primes;
}

// Menghitung prima pada segmen [lo, hi] (inklusif, lo >= 2).
// `buf` dipakai ulang antar segmen agar tidak ada alokasi di dalam loop kerja.
std::uint64_t sieve_segment(std::uint64_t lo, std::uint64_t hi,
                            const std::vector<std::uint32_t>& primes,
                            std::vector<std::uint8_t>& buf) {
    const std::uint64_t len = hi - lo + 1;
    std::memset(buf.data(), 0, static_cast<std::size_t>(len));

    for (std::uint32_t p32 : primes) {
        const std::uint64_t p = p32;
        const std::uint64_t pp = p * p;
        if (pp > hi) break;  // prima dasar diurutkan menaik
        // Mulai dari max(p*p, kelipatan p pertama yang >= lo)
        std::uint64_t start = ((lo + p - 1) / p) * p;
        if (start < pp) start = pp;
        for (std::uint64_t m = start; m <= hi; m += p) {
            buf[static_cast<std::size_t>(m - lo)] = 1;
        }
    }

    std::uint64_t count = 0;
    for (std::uint64_t i = 0; i < len; ++i) count += (buf[static_cast<std::size_t>(i)] == 0);
    return count;
}

// Worker strategi static: satu blok besar [first, last] (inklusif) per thread,
// diproses dalam segmen berukuran kChunk.
void worker_static(std::uint64_t first, std::uint64_t last,
                   const std::vector<std::uint32_t>& primes, ThreadResult& out) {
    try {
        if (first > last) return;  // blok kosong (mis. N sangat kecil)
        std::vector<std::uint8_t> buf(static_cast<std::size_t>(kChunk));
        std::uint64_t total = 0;
        for (std::uint64_t lo = first; lo <= last; lo += kChunk) {
            const std::uint64_t hi = (last - lo >= kChunk - 1) ? lo + kChunk - 1 : last;
            total += sieve_segment(lo, hi, primes, buf);
        }
        out.count = total;
    } catch (...) {
        out.failed = true;
    }
}

// Worker strategi dynamic: berebut chunk berikutnya lewat counter atomik.
void worker_dynamic(std::uint64_t n, std::uint64_t num_chunks,
                    std::atomic<std::uint64_t>& next_chunk,
                    const std::vector<std::uint32_t>& primes, ThreadResult& out) {
    try {
        std::vector<std::uint8_t> buf(static_cast<std::size_t>(kChunk));
        std::uint64_t total = 0;
        for (;;) {
            const std::uint64_t idx = next_chunk.fetch_add(1, std::memory_order_relaxed);
            if (idx >= num_chunks) break;
            const std::uint64_t lo = kRangeStart + idx * kChunk;
            const std::uint64_t hi = (n - lo >= kChunk - 1) ? lo + kChunk - 1 : n;
            total += sieve_segment(lo, hi, primes, buf);
        }
        out.count = total;
    } catch (...) {
        out.failed = true;
    }
}

void print_usage(const char* prog) {
    std::fprintf(stderr, "Pemakaian: %s <static|dynamic> <1|2|4|8> [N]\n", prog);
}

// Parsing angka bulat positif murni (hanya digit), tanpa overflow.
bool parse_u64(const char* s, std::uint64_t& value) {
    if (s == nullptr || *s == '\0') return false;
    std::uint64_t v = 0;
    for (const char* c = s; *c != '\0'; ++c) {
        if (*c < '0' || *c > '9') return false;
        const std::uint64_t d = static_cast<std::uint64_t>(*c - '0');
        if (v > (UINT64_MAX - d) / 10) return false;
        v = v * 10 + d;
    }
    value = v;
    return true;
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 3 || argc > 4) {
        print_usage(argv[0]);
        return 2;
    }

    // --- Validasi argumen ---
    const std::string strategy_name = argv[1];
    Strategy strategy;
    if (strategy_name == "static") {
        strategy = Strategy::Static;
    } else if (strategy_name == "dynamic") {
        strategy = Strategy::Dynamic;
    } else {
        std::fprintf(stderr, "Strategi tidak dikenal: '%s'\n", argv[1]);
        print_usage(argv[0]);
        return 2;
    }

    std::uint64_t threads_u = 0;
    if (!parse_u64(argv[2], threads_u) ||
        !(threads_u == 1 || threads_u == 2 || threads_u == 4 || threads_u == 8)) {
        std::fprintf(stderr, "Jumlah thread harus salah satu dari 1, 2, 4, 8 (diberi: '%s')\n", argv[2]);
        print_usage(argv[0]);
        return 2;
    }
    const unsigned num_threads = static_cast<unsigned>(threads_u);

    std::uint64_t n = kDefaultN;
    if (argc == 4) {
        if (!parse_u64(argv[3], n) || n < kRangeStart) {
            std::fprintf(stderr, "N harus bilangan bulat >= 2 (diberi: '%s')\n", argv[3]);
            return 2;
        }
    }

    // --- Persiapan (di luar timer) ---
    const std::vector<std::uint32_t> primes = base_primes(isqrt(n));
    const std::uint64_t total_numbers = n - kRangeStart + 1;  // jumlah angka pada 2..N
    const std::uint64_t num_chunks = (total_numbers + kChunk - 1) / kChunk;

    std::vector<ThreadResult> results(num_threads);
    std::vector<std::thread> workers;
    workers.reserve(num_threads);
    std::atomic<std::uint64_t> next_chunk{0};

    // Batas blok static: bagi rata, sisa dibagikan satu per satu ke thread awal.
    std::vector<std::uint64_t> block_first(num_threads), block_last(num_threads);
    {
        const std::uint64_t base = total_numbers / num_threads;
        const std::uint64_t rem = total_numbers % num_threads;
        std::uint64_t cursor = kRangeStart;
        for (unsigned t = 0; t < num_threads; ++t) {
            const std::uint64_t size = base + (t < rem ? 1 : 0);
            block_first[t] = cursor;
            block_last[t] = cursor + size - 1;  // jika size == 0 maka last < first (blok kosong)
            cursor += size;
        }
    }

    // --- Pengukuran: mulai tepat sebelum thread dibuat, berhenti setelah semua join ---
    // Untuk threads=1 tetap dibuat 1 thread worker agar overhead pembuatan thread
    // sebanding dengan konfigurasi lainnya.
    bool spawn_failed = false;
    const auto t_start = std::chrono::steady_clock::now();
    try {
        for (unsigned t = 0; t < num_threads; ++t) {
            if (strategy == Strategy::Static) {
                workers.emplace_back(worker_static, block_first[t], block_last[t],
                                     std::cref(primes), std::ref(results[t]));
            } else {
                workers.emplace_back(worker_dynamic, n, num_chunks, std::ref(next_chunk),
                                     std::cref(primes), std::ref(results[t]));
            }
        }
    } catch (const std::exception& e) {
        spawn_failed = true;
        std::fprintf(stderr, "Gagal membuat thread: %s\n", e.what());
    }
    for (auto& w : workers) w.join();
    const auto t_end = std::chrono::steady_clock::now();

    if (spawn_failed) return 1;

    // --- Gabungkan hasil (setelah join, tanpa mutex) ---
    std::uint64_t prime_count = 0;
    for (const auto& r : results) {
        if (r.failed) {
            std::fprintf(stderr, "Salah satu thread gagal (kemungkinan kehabisan memori)\n");
            return 1;
        }
        prime_count += r.count;
    }

    const double seconds = std::chrono::duration<double>(t_end - t_start).count();
    std::printf("HASIL strategi=%s threads=%u waktu_detik=%.6f jumlah_prima=%llu rentang=%llu-%llu\n",
                strategy_name.c_str(), num_threads, seconds,
                static_cast<unsigned long long>(prime_count),
                static_cast<unsigned long long>(kRangeStart),
                static_cast<unsigned long long>(n));
    return 0;
}