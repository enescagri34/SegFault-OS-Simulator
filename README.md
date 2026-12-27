# SegFault OS Simulator

## Proje Hakkında

Sakarya Üniversitesi Bilgisayar Mühendisliği Bölümü 2026-2027 Güz Dönemi İşletim Sistemleri dersi kapsamında geliştirilen çok iş parçacıklı kaynak yönetimi ve kilitlenme analizi simülatörüdür.

## Projenin Özellikleri

- Producer-Consumer mimarisi
- Bounded Buffer yönetimi
- Multithreading
- Mutex ve Semaphore senkronizasyonu
- Deadlock Detection
- Wait-for Graph
- Configuration Parser
- Thread Monitoring
- Loglama
- Performans ölçümü ve analizi

## Kullanılan Teknolojiler

- C
- POSIX Threads (pthread)
- POSIX Semaphore
- GCC
- GNU Make
- Linux / Ubuntu
- Git ve GitHub

## Grup

**Segmentation Fault**

| Üye | Sorumluluk |
|---|---|
| Enes Çağrı Çalışkan | Team Lead & Core System |
| Zeynep Uludağ | Deadlock & Monitoring |
| Erdem Akkaya | Configuration & Performance |

## Proje Durumu

Tam sürüm derlenebilir. Beş zorunlu deneyin ölçümleri, test kayıtları ve teknik rapor depoda bulunmaktadır.

## Teslim Tarihi

27 Aralık 2026 - 23.59

## Derleme ve çekirdek testleri

```bash
make
make test
make check-integration
```

`make` artık bütün modülleri bağlayarak tam sürümü derler. `make MODE=core` yalnızca bağımsız çekirdek demosu/testleri için kullanılabilir; bu demo zorunlu deney değildir. `make full` tam derlemeyi zorlar.

```bash
./simulator configs/experiment1.txt logs/experiment1.log
./simulator configs/experiment3.txt --deadlock logs/experiment3.log
```

İkinci komut için deney 3 yapılandırmasında, 4 üretici ve 5 tüketicinin
içinde en az iki ters yönlü aktarıcı tanımlanmalıdır (ör. `A>C1>B`,
`B>C2>A`). Her iki işçi önce kendi giriş tamponunu kilitler,
sonra diğerinin kilidini bekler. Durdurma sinyali sonunda kilitleri
güvenle bırakır; tespit ve olay sayımı gerçek deadlock modülüne aittir.
Diğer deneylerde `--deadlock` kullanılmamalıdır.

## Olay günlüğü

Her üretim/tüketim olayı, ilgili mutex tutulurken yazılır. Bu nedenle günlükteki
sıra tamponda gerçekleşen sırayla aynıdır:

```text
[     0.010] P1 MUTEX R0(A) acquired
[     0.010] P1 PRODUCED 1 -> buffer A
[     0.010] P1 MUTEX R0(A) released
```

`R0(A)`, A tamponunu koruyan 0 numaralı kaynaktır (mutex). `WAIT` satırları
bloke olunan anı, `CONTENTION` satırları bir mutex'in sahibini ve bekleyenlerini,
`WFG` satırları kilitlenmedeki "kim kimi bekliyor" kenarlarını gösterir.

## Entegrasyon sözleşmesi

- `monitor_try_acquire` POSIX `pthread_mutex_trylock` gibi 0, EBUSY veya
  hata kodu döndürür; mutex sahipliğini ve başarılı alımda bekleme durumunu
  tutarlı biçimde günceller. `monitor_release` sahipliği ve gerçek unlock'u
  atomik bir izleme işlemi olarak yönetir. İzleyici tampon mutex'lerini almadan
  yalnızca snapshot okumalıdır.
- Kimlikler yapılandırma dizilerinin sıfır tabanlı indeksleridir. Mutex
  kaynak kimliği tampon indeksidir. `WAIT_BUFFER_EMPTY/FULL` kapasite
  beklemesidir; tek başına deadlock değildir, ancak bekleyenler yalnızca
  birbirlerini bekliyorsa kapasite kilitlenmesi olarak bildirilir.
- `metrics_record_production` harici üreticinin başarılı push'unu,
  `metrics_record_consumption` başarılı pop'u ölçer. `final_consumption=true`
  sistemden çıkan öğedir; aktarıcı pop'larında false geçilir. Aktarım
  ayrıca çekirdek özetinde sayılır. İşleme süresi uyku ile simüle edilir.
- `metrics_record_wait` gerçekten beklenen her mutex/semafor olayının
  monotonik süre ölçümünü (ns) bir kez alır, durdurulan beklemeler dahil.
  Normal zamanlama uykusu bloke süresine dahil değildir.
- `main` logger, metrics ve monitor modüllerini işçilerden önce başlatır;
  stop, join ve kaynak temizliği sırasını uygular. Config yükleyici
  başarısız yüklemede de `config_free` çağrısını güvenli desteklemelidir.
- `make test` FIFO, MPMC stres, pipeline, durdurma, ters kilitlerin
  bırakılması ve test taklitleri ile arayüz çağrılarını sınar.
  Ayrıca gerçek takım modüllerini, yapılandırma, sahiplik, eşzamanlı log, log sırası, mutex ve kapasite kilitlenmesi üzerinden sınar.

## Zorunlu performans deneyleri

```bash
make experiments
```

Deneyler ayrı ayrı ve sırayla 60 saniye çalışır (toplam yaklaşık 5 dakika).
Deney 3 kontrollü olarak iki tampon mutex'ini ters sırada kilitler. Deney 5'te
döngüsel veri aktarımı normal çalışır; yapay deadlock seçeneği kapalıdır.

- `logs/experiment1.log` ... `logs/experiment5.log`: gerçek terminal özetleri ve işçi bazında bloke süreleri.
- `logs/experiment*.events.sample.log`: üretim/tüketim/kilit/gözlem olaylarından gerçek örnekler.
- `build/experiments/*.events.log`: yeniden çalıştırıldığında tam olay günlükleri (büyük boyut nedeniyle Git dışında).
- `logs/experiment_results.csv`: beş koşudan ayrıştırılıp tutarlılığı doğrulanan metrikler.
- `SEGFAULT_VERBOSE=1`: tüm olayları terminale de yazdırır; varsayılan olarak terminalde izleyici ve sonuç özetleri vardır.
- `docs/REPORT.pdf`: kaynak kod içermeyen teknik rapor (9 sayfa).

Performans ölçümleri tek bir çalışma ortamında yapılan tek koşudan alınmıştır;
aynı yapılandırma farklı donanımda farklı sayısal sonuç verebilir.
Kilitlenme izleyicisi iki tür döngüsel beklemeyi tespit eder: mutex sahipliği
çevrimleri ve dolu/boş tamponların karşılıklı beklenmesi (ör. `A>C1>B` ile `B>C2>A`
iken iki tamponun da dolması). İlerleyebilen bir işçinin sona erdirebileceği
sıradan kapasite beklemeleri deadlock sayılmaz.

## Teslim ZIP paketi

```bash
bash scripts/package_submission.sh
```

Oluşturulan `build/SegmentationFault.zip` dosyasını SABİS'e yüklemeden önce
grup üyelerinin adlarını, raporu, kodu, güncel son teslim tarihini
ve GitHub'daki okuma izinlerini doğrulayın. Grup üyelerinin kendi anlamlı
commit'lerini gerçekleştirmesi yönergede ayrıca zorunludur.

<!-- son kontrol yapildi -->
