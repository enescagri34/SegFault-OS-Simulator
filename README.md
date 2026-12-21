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

Geliştirme aşamasındadır.

## Teslim Tarihi

27 Aralık 2026 - 23.59

## Derleme ve çekirdek testleri

```bash
make
make test
make check-integration
```

Takımın `config.c`, `metrics.c`, `monitor.c`, `logger.c`, `deadlock.c` dosyaları
henüz boşsa `make` bağımsız çekirdek demosunu derler; `./simulator` iki saniyelik
bir pipeline çalıştırır. Bu demo zorunlu performans deneylerinin sonucu değildir.
`make MODE=core` ile bu sürüm açıkça seçilebilir.

Takım modülleri tamamlandığında `make` otomatik olarak tam sürümü seçer.
`make full` veya `make MODE=full` ile tam bağlantı zorlanabilir.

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

## Entegrasyon sözleşmesi

- `monitor_try_acquire` POSIX `pthread_mutex_trylock` gibi 0, EBUSY veya
  hata kodu döndürür; mutex sahipliğini ve başarılı alımda bekleme durumunu
  tutarlı biçimde günceller. `monitor_release` sahipliği ve gerçek unlock'u
  atomik bir izleme işlemi olarak yönetir. İzleyici tampon mutex'lerini almadan
  yalnızca snapshot okumalıdır.
- Kimlikler yapılandırma dizilerinin sıfır tabanlı indeksleridir. Mutex
  kaynak kimliği tampon indeksidir. `WAIT_BUFFER_EMPTY/FULL` kapasite
  beklemesidir ve tek başına mutex deadlock'u değildir.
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
  Gerçek deadlock algoritması veya beş adet 60 saniyelik deneyin
  sonuçlarını doğruladığı anlamına gelmez.
