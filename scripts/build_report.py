"""Deney logları, CSV ve yapılandırmalardan 9 sayfalık teknik PDF üretir.

Rapordaki ölçümler elle yazılmaz: logs/ ve configs/ klasörlerinden okunur.
Çalıştırma (Linux): python3 scripts/build_report.py
Gerekenler: python3-reportlab ve fonts-dejavu-core
"""
from pathlib import Path
import csv
import math
import os
import re
from xml.sax.saxutils import escape
from reportlab.pdfgen import canvas
from reportlab.lib.pagesizes import A4
from reportlab.lib import colors
from reportlab.lib.styles import ParagraphStyle
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import Paragraph, Table, TableStyle

ROOT = Path(__file__).resolve().parents[1]
TOTAL_PAGES = 9
MEMBERS = [("Zeynep Uludağ", "B241210029"),
           ("Erdem Talha Akkaya", "B241210382"),
           ("Enes Çağrı Çalışkan", "B241210088")]
NAMES = ["Düşük yük", "Yüksek yük", "Kilitlenme", "Darboğaz", "Döngüsel bağımlılık"]

# --- Veriler ---------------------------------------------------------------

with (ROOT / "logs/experiment_results.csv").open(encoding="utf-8", newline="") as f:
    results = list(csv.DictReader(f))
assert len(results) == 5


def read(path):
    return (ROOT / path).read_text(encoding="utf-8").replace("\r\n", "\n")


def load_threads(i):
    """Terminal özetinden işçi adı, üretim, tüketim ve bloke süresini okur."""
    found = re.findall(r"^THREAD id=\d+ name=(\S+) produced=(\d+) consumed=(\d+)"
                       r" .*blocked_ms=([0-9.]+)$", read(f"logs/experiment{i}.log"), re.M)
    assert len(found) == [4, 20, 9, 14, 12][i-1]
    return [(n, int(p), int(q), float(ms)/1000) for n, p, q, ms in found]


def producer_limit(i):
    """Yapılandırmadaki üretici aralıklarına göre saniyede en çok üretim."""
    gaps = re.findall(r"^P\d+:(\d+)\s*$", read(f"configs/experiment{i}.txt"), re.M)
    return sum(1000/int(g) for g in gaps)


threads = {i: load_threads(i) for i in range(1, 6)}
limits = [producer_limit(i) for i in range(1, 6)]
thr = [float(r["throughput_items_s"]) for r in results]


def share(i, prefix):
    """P veya C işçilerinin çalışma süresinde bloke kaldığı ortalama yüzde."""
    v = [t[3] for t in threads[i] if t[0][0] == prefix]
    return min(100.0, 100*sum(v)/len(v)/float(results[i-1]["elapsed_s"]))


events3 = read("logs/experiment3.events.sample.log")


def stamp(pattern):
    """Deney 3 olay örneğinde satırın ilk geçtiği anı (sn) döndürür."""
    m = re.search(r"^\[\s*([0-9.]+)\] " + pattern, events3, re.M)
    assert m, pattern
    return m[1].replace(".", ",")


blocked3 = re.search(r"MONITOR blocked mutex=(\d+) buffer_empty=(\d+)", events3)
assert blocked3


def number(value, decimals=0):
    n = float(value)
    return f"{n:,.{decimals}f}".replace(",", "_").replace(".", ",").replace("_", ".")

# --- Görünüm ---------------------------------------------------------------

for font, filename in [("DVS", "DejaVuSans.ttf"), ("DVB", "DejaVuSans-Bold.ttf")]:
    pdfmetrics.registerFont(TTFont(font, "/usr/share/fonts/truetype/dejavu/" + filename))
pdfmetrics.registerFontFamily("DVS", normal="DVS", bold="DVB", italic="DVS", boldItalic="DVB")

W, H = A4
M = 49
AW = W - 2*M
NAVY = colors.HexColor("#18344b")
BLUE = colors.HexColor("#206786")
CHART = colors.HexColor("#1d6fb5")
ORANGE = colors.HexColor("#c2611f")
TEAL = colors.HexColor("#087f79")
GRAY = colors.HexColor("#4d5c68")
LIGHT = colors.HexColor("#eaf2f5")
LINE = colors.HexColor("#d0dfe4")
DANGER = colors.HexColor("#a23f36")
INK = colors.HexColor("#202c37")
WHITE = colors.white

body = ParagraphStyle("body", fontName="DVS", fontSize=10, leading=14.6, textColor=INK)
small = ParagraphStyle("small", fontName="DVS", fontSize=9, leading=12.8, textColor=GRAY)
cell = ParagraphStyle("cell", fontName="DVS", fontSize=8.8, leading=12, textColor=INK)
cellhead = ParagraphStyle("head", fontName="DVB", fontSize=8.6, leading=11.6, textColor=WHITE)
out = ROOT/"docs/REPORT.pdf"
c = canvas.Canvas(str(out), pagesize=A4, pageCompression=1)
c.setTitle("SegFault OS Simulator - Teknik Rapor")
c.setAuthor("Segmentation Fault: " + ", ".join(n for n, _ in MEMBERS))
c.setSubject("İşletim Sistemleri Dersi Projesi")
y = H - 62
page = 0


def txt(x, yy, value, font="DVS", size=10, color=INK):
    c.setFont(font, size); c.setFillColor(color); c.drawString(x, yy, value)


def lines(value, style=body, gap=9):
    global y
    # "Tablo 4" gibi ifadeler satır sonunda bölünmesin.
    value = re.sub(r"\b(Tablo|Şekil|Bölüm|Deney) (\d)", "\\1\u00a0\\2", value)
    p = Paragraph(value, style)
    _, h = p.wrap(AW, 1000)
    if y-h < 46:
        raise RuntimeError(f"Page {page}: content overflow ({y-h})")
    p.drawOn(c, M, y-h)
    y -= h+gap


def sub(heading):
    global y
    y -= 4
    c.bookmarkPage(heading); c.addOutlineEntry(heading, heading, 1)
    txt(M, y-12, heading, "DVB", 12, BLUE)
    y -= 21


def caption(value, gap=5):
    lines(value, small, gap)


def table(title, headers, rows, widths, gap=11, pad=5):
    """Başlığı üstte, numaralı tablo."""
    global y
    caption(title)
    data = [[Paragraph(escape(str(v)), cellhead) for v in headers]]
    data += [[Paragraph(escape(str(v)), cell) for v in row] for row in rows]
    t = Table(data, colWidths=widths, hAlign="LEFT", repeatRows=1)
    t.setStyle(TableStyle([
        ("BACKGROUND", (0, 0), (-1, 0), NAVY),
        ("ROWBACKGROUNDS", (0, 1), (-1, -1), [WHITE, LIGHT]),
        ("VALIGN", (0, 0), (-1, -1), "TOP"),
        ("TOPPADDING", (0, 0), (-1, -1), pad), ("BOTTOMPADDING", (0, 0), (-1, -1), pad),
        ("LEFTPADDING", (0, 0), (-1, -1), 7), ("RIGHTPADDING", (0, 0), (-1, -1), 5),
        ("LINEBELOW", (0, 1), (-1, -1), 0.35, LINE),
    ]))
    _, h = t.wrap(AW, 1000)
    if y-h < 45:
        raise RuntimeError(f"Table overflow on page {page} ({y-h})")
    t.drawOn(c, M, y-h)
    y -= h + gap


def notice(value):
    global y
    p = Paragraph(value, small)
    _, h = p.wrap(AW-24, 1000)
    if y-h-16 < 46:
        raise RuntimeError(f"Notice overflow on page {page} ({y-h-16})")
    c.setFillColor(LIGHT); c.roundRect(M, y-h-16, AW, h+16, 6, stroke=0, fill=1)
    p.drawOn(c, M+12, y-h-8)
    y -= h+26


def header(title, outline=True):
    global y, page
    page += 1
    c.setFillColor(NAVY); c.rect(0, H-8, W, 8, fill=1, stroke=0)
    txt(M, H-36, "SAKARYA ÜNİVERSİTESİ  |  BİLGİSAYAR MÜHENDİSLİĞİ", "DVB", 8, GRAY)
    if outline:
        c.bookmarkPage(title); c.addOutlineEntry(title, title, 0)
    txt(M, H-76, title, "DVB", 19, NAVY)
    c.setStrokeColor(LINE); c.setLineWidth(1); c.line(M, H-90, W-M, H-90)
    y = H-106


def finish():
    c.setStrokeColor(LINE); c.setLineWidth(1); c.line(M, 39, W-M, 39)
    txt(M, 24, "Segmentation Fault  ·  İşletim Sistemleri Dersi", size=8, color=GRAY)
    c.setFont("DVB", 8); c.setFillColor(GRAY)
    c.drawRightString(W-M, 24, f"{page} / {TOTAL_PAGES}")
    print(f"sayfa {page}: altta kalan bosluk {y-42:.0f} pt")
    c.showPage()


def node(x, yy, ww, hh, top, bottom="", fill=LIGHT):
    c.setFillColor(fill); c.setStrokeColor(LINE); c.setLineWidth(1)
    c.roundRect(x, yy, ww, hh, 6, stroke=1, fill=1)
    c.setFillColor(NAVY); c.setFont("DVB", 9.5)
    c.drawCentredString(x+ww/2, yy+hh/2+(3 if bottom else -3), top)
    if bottom:
        c.setFillColor(GRAY); c.setFont("DVS", 8)
        c.drawCentredString(x+ww/2, yy+hh/2-10, bottom)


def arrow(x1, y1, x2, y2, col=TEAL):
    c.setStrokeColor(col); c.setFillColor(col); c.setLineWidth(1.4)
    c.line(x1, y1, x2, y2)
    a = math.atan2(y2-y1, x2-x1)
    p = c.beginPath(); p.moveTo(x2, y2)
    p.lineTo(x2-7*math.cos(a-0.45), y2-7*math.sin(a-0.45))
    p.lineTo(x2-7*math.cos(a+0.45), y2-7*math.sin(a+0.45))
    p.close(); c.drawPath(p, fill=1, stroke=0)


def bar(x, yy, width, height, color):
    if width > 0:
        c.setFillColor(color)
        c.roundRect(x, yy, max(width, 1), height, min(3, width/2), stroke=0, fill=1)

# --- 1. Kapak --------------------------------------------------------------

page = 1
c.bookmarkPage("Kapak"); c.addOutlineEntry("Kapak", "Kapak", 0)
c.setFillColor(NAVY); c.rect(0, H-18, W, 18, fill=1, stroke=0)
txt(M, H-90, "SAKARYA ÜNİVERSİTESİ", "DVB", 16, NAVY)
txt(M, H-115, "Bilgisayar Mühendisliği Bölümü", size=12, color=GRAY)
txt(M, H-137, "2026-2027 Güz Dönemi", size=11, color=GRAY)
c.setFillColor(BLUE); c.rect(M, H-174, AW, 3, fill=1, stroke=0)
txt(M, H-222, "Ders: İşletim Sistemleri", "DVB", 13, TEAL)
txt(M, H-268, "SegFault OS Simulator", "DVB", 28, NAVY)
txt(M, H-304, "Çok İş Parçacıklı Kaynak Yönetimi", "DVB", 18, BLUE)
txt(M, H-330, "ve Kilitlenme Analizi", "DVB", 18, BLUE)
txt(M, H-368, "TEKNİK RAPOR", "DVB", 13, TEAL)
c.setFillColor(LIGHT); c.roundRect(M, H-578, AW, 164, 9, stroke=0, fill=1)
txt(M+19, H-442, "Grup: Segmentation Fault", "DVB", 13, NAVY)
txt(M+19, H-473, "Grup üyeleri", "DVB", 9, GRAY)
txt(M+300, H-473, "Öğrenci numarası", "DVB", 9, GRAY)
for i, (name, student_no) in enumerate(MEMBERS):
    txt(M+19, H-498-i*28, name, "DVS", 13, INK)
    txt(M+300, H-498-i*28, student_no, "DVS", 13, INK)
txt(M, H-626, "Teslim tarihi: 27 Aralık 2026", size=11, color=GRAY)
y = H-650
finish()

# --- 2. Giriş --------------------------------------------------------------

header("1. Giriş")
lines("Bu projede, birden fazla üretici ve tüketici iş parçacığının sınırlı tamponlar üzerinden veri paylaştığı bir simülatör geliştirilmiştir. Amaç bir işletim sistemi yazmak değil; eşzamanlılık, senkronizasyon ve kilitlenme konularını çalışan, izlenebilen ve ölçülebilen bir uygulama üzerinde incelemektir. Uygulama C diliyle ve POSIX iş parçacıklarıyla yazılmıştır, Linux üzerinde make komutuyla derlenir.")
sub("1.1 Problem tanımı")
lines("Üreticiler belirli aralıklarla tamsayı üretip bir tampona ekler. Tüketiciler tampondan bir öğe alır, öğe tampondan silinir ve tüketici hesaplamayı temsil etmek için belirli bir süre uyur. Bazı tüketiciler aldıkları öğeyi başka bir tampona ekler; bu raporda bunlara <b>aktarıcı</b> denir.")
lines("Bu yapıda üç temel sorun vardır. Aynı tampona aynı anda yazılması veri kaybına ve yarış durumuna yol açabilir. Tampon doluyken üreticinin, boşken tüketicinin beklemesi gerekir. Son olarak, iş parçacıkları birbirinin tuttuğu kaynakları beklemeye başlarsa sistem tamamen durabilir; buna kilitlenme denir.")
sub("1.2 Hedefler")
lines("Tablo 1, projenin hedeflerini ve her hedefin uygulamada nasıl karşılandığını özetler.")
table("<b>Tablo 1.</b> Hedefler ve uygulamadaki karşılıkları", ["Hedef", "Uygulamadaki karşılığı"], [
    ("Eşzamanlı çalışma", "Her üretici, tüketici ve aktarıcı ayrı bir POSIX iş parçacığıdır."),
    ("Güvenli veri paylaşımı", "İlk giren ilk çıkar (FIFO) düzeninde dairesel tampon; her tamponda bir mutex ve iki semafor."),
    ("Yapılandırılabilirlik", "Tamponlar, bağlantılar, aralıklar ve çalışma süresi metin dosyasından okunur."),
    ("İzlenebilirlik", "Üretim, tüketim, kilit alma/bırakma ve kilitlenme olayları zaman damgasıyla günlüğe yazılır."),
    ("Kilitlenme tespiti", "Ayrı bir izleyici iş parçacığı, Bekleme Grafiği (Wait-for Graph) ve çizge indirgeme ile döngüsel beklemeyi arar."),
    ("Performans ölçümü", "Verim, ortalama bekleme, bloke olma süresi ve kilitlenme sıklığı ölçülür."),
], [140, AW-140])
sub("1.3 Raporun düzeni")
lines("Bölüm 2 genel tasarımı, Bölüm 3 senkronizasyonu, Bölüm 4 kilitlenme tespitini anlatır. Bölüm 5 yönergedeki beş deneyi tanımlar, Bölüm 6 ölçüm sonuçlarını yorumlar, Bölüm 7 ise bulguları ve sınırlılıkları özetler.")
notice("Ölçülen bütün değerler, her biri 60 saniye süren beş deneyin terminal çıktılarından ve olay günlüklerinden alınmıştır. Yönergede isteğe bağlı olan CPU kullanımı ölçülmemiştir.")
finish()

# --- 3. Tasarım ------------------------------------------------------------

header("2. Tasarım Yaklaşımı")
lines("Uygulama, her biri tek bir işten sorumlu modüllere ayrılmıştır. Şekil 1 modüller arasındaki temel akışı, Tablo 2 ise modüllerin görevlerini gösterir.")
bw, bh, gx, gy = 146, 36, (AW-3*146)/2, 22
x1, x2, x3 = M, M+bw+gx, M+2*(bw+gx)
r1 = y-bh; r2 = r1-bh-gy; r3 = r2-bh-gy
node(x1, r1, bw, bh, "Yapılandırma", "dosyayı okur ve denetler")
node(x2, r1, bw, bh, "Ana program", "başlatır, durdurur, temizler")
node(x3, r1, bw, bh, "İş parçacıkları", "üretici, tüketici, aktarıcı")
node(x3, r2, bw, bh, "Tamponlar", "mutex ve semaforlarla korunur")
node(x2, r2, bw, bh, "İzleme tablosu", "durum ve kilit sahipliği")
node(x2, r3, bw, bh, "Kilitlenme izleyicisi", "20 ms'de bir denetler")
node(x3, r3, bw, bh, "Günlük ve metrikler", "olaylar, sayaçlar, süreler")
arrow(x1+bw, r1+bh/2, x2, r1+bh/2); arrow(x2+bw, r1+bh/2, x3, r1+bh/2)
arrow(x3+bw/2, r1, x3+bw/2, r2+bh); arrow(x3, r2+bh/2, x2+bw, r2+bh/2)
arrow(x2+bw/2, r2, x2+bw/2, r3+bh); arrow(x2+bw, r3+bh/2, x3, r3+bh/2)
arrow(x3+bw/2, r2, x3+bw/2, r3+bh)
y = r3-9
caption("<b>Şekil 1.</b> Modüller arasındaki temel veri akışı. İzleyici tamponlara dokunmaz, yalnızca izleme tablosunun kopyasını okur.", 8)
table("<b>Tablo 2.</b> Modüller ve görevleri", ["Modül", "Görevi"], [
    ("Ana program", "Kaynakları oluşturur, iş parçacıklarını başlatır, süreyi izler, güvenli kapanışı ve veri korunumu denetimini yapar."),
    ("Üretici / Tüketici", "Üretim ve tüketim döngülerini yürütür. Aktarıcı, tüketici modülünün iki tampona bağlı biçimidir."),
    ("Tampon", "Ekleme, çıkarma ve dolu/boş denetimi yapan FIFO kuyruğudur."),
    ("Senkronizasyon", "Durdurulabilir mutex ve semafor beklemelerini sağlar; bekleme süresini ölçer."),
    ("İzleme / Kilitlenme", "İlki durumları ve kilit sahiplerini tutar, ikincisi bunlardan kilitlenme arar."),
    ("Günlük / Metrikler", "İlki olay satırlarını bölünmeden yazar, ikincisi sayaçları ve süreleri toplar."),
], [122, AW-122], pad=4)
sub("2.1 Yapılandırma dosyası")
lines("Yapılandırma dosyası tampon boyutlarını, çalışma süresini, üretici-tüketici bağlantılarını ve her iş parçacığının milisaniye cinsinden aralığını içerir. Satırların sırası önemli değildir; yorumlar ve boş satırlar atlanır. Tekrarlanan tanım, eksik aralık, tanımsız tampon, sıfır kapasite ve üçten az iş parçacığı gibi durumlarda dosya açıklayıcı bir hata iletisiyle reddedilir.")
sub("2.2 Çalışma ve kapanış sırası")
lines("Önce tamponlar, günlük, metrikler ve izleme tablosu hazırlanır; sonra izleyici ve işçiler başlatılır. Süre dolduğunda veya kullanıcı programı kestiğinde bütün iş parçacıklarının okuduğu ortak durdurma bayrağı etkinleştirilir. Bütün iş parçacıklarının bitmesi beklenir, özet yazdırılır ve kaynaklar en son serbest bırakılır.")
notice("<b>Veri korunumu denetimi:</b> Kapanışta üretilen öğe sayısının; tüketilen, tamponda kalan ve aktarıcının elinde kalan öğelerin toplamına eşit olduğu denetlenir. Eşitlik bozulursa program hata verir.")
finish()

# --- 4. Senkronizasyon -----------------------------------------------------

header("3. Senkronizasyon Tasarımı")
lines("Her tamponda bir mutex ve iki sayaçlı semafor vardır. <b>Mutex</b>, tampon verisine aynı anda tek iş parçacığının erişmesini sağlar. <b>Boş hücre semaforu</b> eklenebilecek yer sayısını, <b>dolu hücre semaforu</b> alınabilecek öğe sayısını tutar. Başlangıçta ilki kapasiteye, ikincisi sıfıra eşittir. Tablo 3 ekleme ve çıkarma işlemlerinin adımlarını karşılaştırır.")
table("<b>Tablo 3.</b> Ekleme ve çıkarma işlemlerinin adımları", ["Adım", "Ekleme (üretici)", "Çıkarma (tüketici)"], [
    ("1", "Boş hücre semaforundan izin alır; tampon doluysa bekler.", "Dolu hücre semaforundan izin alır; tampon boşsa bekler."),
    ("2", "Mutex'i alır ve kritik bölgeye girer.", "Mutex'i alır ve kritik bölgeye girer."),
    ("3", "Öğeyi yazma konumuna koyar, konumu ilerletir.", "Okuma konumundaki öğeyi alır, konumu ilerletir."),
    ("4", "Olayı günlüğe yazar ve mutex'i bırakır.", "Olayı günlüğe yazar ve mutex'i bırakır."),
    ("5", "Dolu hücre semaforunu bir artırır.", "Boş hücre semaforunu bir artırır."),
], [42, (AW-42)/2, (AW-42)/2])
dy = y-58
for i in range(6):
    x = M+i*54
    c.setFillColor(LIGHT if i < 3 else WHITE); c.setStrokeColor(GRAY); c.setLineWidth(0.8)
    c.rect(x, dy+17, 50, 36, stroke=1, fill=1)
    c.setFont("DVB" if i < 3 else "DVS", 12 if i < 3 else 8)
    c.setFillColor(NAVY if i < 3 else GRAY)
    c.drawCentredString(x+25, dy+(31 if i < 3 else 32), str(10*(i+1)) if i < 3 else "boş")
txt(M, dy+4, "↑ okuma konumu", size=8.5, color=TEAL)
txt(M+162, dy+4, "↑ yazma konumu", size=8.5, color=TEAL)
txt(M+340, dy+43, "Öğe sayısı: 3", "DVB", 9.5, INK)
txt(M+340, dy+29, "Boş hücre semaforu: 3", size=9, color=GRAY)
txt(M+340, dy+15, "Dolu hücre semaforu: 3", size=9, color=GRAY)
y = dy-7
caption("<b>Şekil 2.</b> Kapasitesi 6 olan dairesel tamponda, üç öğe eklendikten sonraki örnek durum. Konumlar sona gelince başa döner.", 8)
sub("3.1 Karşılıklı dışlama ve kilit sırası")
lines("Öğe dizisi, okuma/yazma konumları ve öğe sayacı yalnızca mutex tutulurken değiştirilir. Sıra her zaman aynıdır: önce semafor izni, sonra mutex. Bu sıra önemlidir; mutex önce alınsaydı, dolu tamponda bekleyen üretici kilidi elinde tutar ve tamponu boşaltacak tüketici içeri giremezdi.")
lines("Tüketici, öğeyi işlerken (uyurken) hiçbir kilit tutmaz. Aktarıcı da giriş tamponunun kilidini bıraktıktan sonra çıkış tamponuna geçer; yani normal çalışmada bir iş parçacığı aynı anda iki tampon kilidi tutmaz. Bunun tek istisnası, Deney 3'te bilerek oluşturulan kilitlenmedir.")
sub("3.2 Bekleme ve güvenli durdurma")
lines("Hiçbir iş parçacığı sonsuz süreyle uykuda kalmaz. Semafor beklemesi en çok 10 ms'lik dilimlerle, mutex beklemesi 1 ms aralıklı denemelerle yapılır; her denemede durdurma bayrağına bakılır. Uzun uykular da 10 ms'lik parçalara bölünür. Durdurma sırasında izni alınmış ama kullanılmamış bir hücre varsa izin semafora geri verilir.")
sub("3.3 Doğruluğun günlükten gösterilmesi")
lines("Kilidin alınması, üretim/tüketim ve kilidin bırakılması olayları mutex tutulurken yazılır. Bu yüzden günlükteki sıra, tamponda gerçekleşen sırayla aynıdır. Otomatik test günlüğü okuyarak şunları doğrular: bir mutex'in aynı anda tek sahibi vardır, her ekleme/çıkarma kritik bölgenin içindedir ve tampondaki öğe sayısı sıfırın altına inmez, kapasiteyi aşmaz.")
finish()

# --- 5. Kilitlenme ---------------------------------------------------------

header("4. Kilitlenme (Deadlock) Tespit Yöntemi")
lines("Kilitlenmeyi ayrı bir izleyici iş parçacığı arar. İzleme tablosu, her iş parçacığının durumunu ve her mutex'in sahibini tek bir kilit altında tutar. İzleyici 20 ms'de bir bu tablonun tutarlı bir kopyasını alır ve kopya üzerinde çalışır. Tampon kilitlerini hiç almadığı için kendisi kilitlenmeye katılamaz. Tablo 4 aranan durumları özetler.")
table("<b>Tablo 4.</b> İzleyicinin tespit ettiği durumlar", ["Durum", "Nasıl bulunur?", "Kullanıcıya nasıl gösterilir?"], [
    ("Döngüsel bekleme (mutex)", "Bekleme Grafiğinde kapalı çevrim aranır.", "Kilitlenme uyarısı; kimin kimi hangi kilit için beklediği."),
    ("Döngüsel bekleme (tampon kapasitesi)", "Çizge indirgeme; sonucun 500 ms değişmemesi beklenir.", "Kilitlenme uyarısı; bekleyenler ve bekledikleri tampon."),
    ("Bloke olmuş iş parçacıkları", "Tablodaki durum ve bekleme nedeni sayılır.", "Yaklaşık saniyede bir, nedene göre sayılar."),
    ("Kaynak çekişmesi", "Her mutex için bekleyenler listelenir.", "Bekleyen sayısı değiştiğinde kilidin sahibi ve bekleyenler."),
], [138, 176, AW-314])
dy = y-94
nw = 150
node(M+26, dy+48, nw, 42, "C1", "A tamponunun kilidini tutuyor")
node(M+AW-26-nw, dy+48, nw, 42, "C2", "B tamponunun kilidini tutuyor")
arrow(M+28+nw, dy+77, M+AW-28-nw, dy+77, DANGER)
arrow(M+AW-28-nw, dy+61, M+28+nw, dy+61, DANGER)
c.setFont("DVS", 8.5); c.setFillColor(DANGER)
c.drawCentredString(W/2, dy+82, "B kilidini bekliyor")
c.drawCentredString(W/2, dy+49, "A kilidini bekliyor")
node(M+66, dy, 70, 26, "A kilidi"); node(M+AW-136, dy, 70, 26, "B kilidi")
arrow(M+101, dy+26, M+101, dy+48); arrow(M+AW-101, dy+26, M+AW-101, dy+48)
y = dy-7
caption("<b>Şekil 3.</b> Deney 3'teki Bekleme Grafiği çevrimi. Yeşil oklar kilidin sahibini, kırmızı oklar bekleme ilişkisini gösterir.", 8)
sub("4.1 Mutex çevrimi: Bekleme Grafiği")
lines("Bir mutex bekleyen her iş parçacığından o mutex'in sahibine yönlü bir kenar çizilir. Bir iş parçacığı aynı anda tek mutex bekleyebildiği için her düğümden en fazla bir kenar çıkar. İzleyici kenarları takip eder; izlediği yol üzerindeki bir düğüme geri dönerse çevrim, yani kilitlenme vardır (Şekil 3). Her düğüm bir kez incelendiğinden bu tarama iş parçacığı sayısıyla doğrusal büyür.")
sub("4.2 Tampon kapasitesinden doğan çevrim")
lines("Kilitlenme, hiçbir mutex tutulmadan da oluşabilir. C1 A'dan alıp B'ye, C2 de B'den alıp A'ya öğe taşıyorsa ve iki tampon da dolarsa herkes birbirini bekler. Bir tamponda birden çok iş parçacığı yer açabileceği için burada tek kenar takip etmek yetmez; çizge indirgeme uygulanır. İlerleyebilen birinin sona erdirebileceği beklemeler sırayla elenir. Geriye yalnızca birbirini bekleyenler kalırsa ve durumları 500 ms boyunca hiç değişmezse kilitlenme bildirilir.")
sub("4.3 Sayma kuralları ve sınırlar")
lines("Süren bir çevrim her denetimde yeniden sayılmaz; yalnızca yeni çevrimler sayılır. Mutex çevrimi varken oluşan tampon beklemeleri onun sonucu kabul edilir ve ayrıca sayılmaz. Hiç üreticisi olmayan bir tamponu beklemek kilitlenme değildir, çünkü ortada döngü yoktur. İzleyici kilitlenmeyi bulur ve bildirir, ancak kendiliğinden çözmez; bekleyenler simülasyon süresi dolunca durdurma bayrağıyla serbest kalır.")
finish()

# --- 6. Deneyler -----------------------------------------------------------

r1_, r2_, r3_, r4_, r5_ = results
header("5. Deneyler")
lines("Yönergedeki beş deney aynı ortamda (Debian 13 sanal makinesi, 4 sanal çekirdek, gcc 14.2) sırayla ve 60'ar saniye çalıştırılmıştır. Tablo 5 parametreleri gösterir; köşeli parantez içindeki sayı tampon kapasitesidir.")
table("<b>Tablo 5.</b> Deney parametreleri", ["Deney", "Üreticiler", "Tüketiciler", "Tamponlar", "Özel durum"], [
    ("1. Düşük yük", "2 adet, 10 ms", "2 adet, 10 ms", "A[6]", "Temel çalışma"),
    ("2. Yüksek yük", "10 adet, 10 ms", "10 adet, 10 ms", "A[20]", "Yoğun eşzamanlılık"),
    ("3. Kilitlenme", "4 adet, 10 ms", "5 adet, 10 ms", "A[5], B[5]", "Kilitler zıt sırada alınır"),
    ("4. Darboğaz", "4 adet, 50 ms", "10 adet, 10 ms", "A[5]", "Üretim yavaş, tüketim hızlı"),
    ("5. Döngüsel bağımlılık", "2 adet, 100 ms", "10 adet, 10 ms", "A[5], B[5]", "Veri A ile B arasında döner"),
], [122, 88, 90, 66, AW-366], pad=4)
lines("Deney 5'te 2 tüketici A'dan alıp B'ye, 6 tüketici B'den alıp A'ya aktarır; kalan 2 tüketici A'daki öğeleri sistemden çıkarır.")
sub("5.1 Ölçülen metrikler")
lines("Tablo 6 metriklerin nasıl hesaplandığını açıklar. Üretim aralığı ve işleme süresi için yapılan normal uykular beklemeye dahil edilmez.")
table("<b>Tablo 6.</b> Metriklerin tanımı", ["Metrik", "Hesaplama"], [
    ("Verim (öğe/sn)", "Sistemden çıkan öğe sayısı / geçen süre. Aktarımlar katılmaz."),
    ("Ortalama bekleme (ms)", "Mutex veya tampon için bloke geçen toplam süre / bekleme olayı sayısı."),
    ("Bloke olma süresi (sn)", "Her iş parçacığı için bloke geçen sürelerin toplamı."),
    ("Kilitlenme sıklığı", "Tespit edilen farklı kilitlenme sayısı / geçen süre (dakika)."),
], [140, AW-140], pad=4)
sub("5.2 Deney 3'te kilitlenmenin oluşturulması")
lines(f"C1 ve C2 aktarıcıları A ve B tamponlarının kilitlerini zıt sırada alır. İkisi de ilk kilidini almadan ikinciye geçmediği için kilitlenme rastlantıya bırakılmaz. Tablo 7'de görüldüğü gibi kilitlenme, başlangıçtan {stamp('DEADLOCK DEADLOCK')} saniye sonra bulunmuştur.")
table("<b>Tablo 7.</b> Deney 3 olay günlüğünden seçilen olaylar", ["Zaman (sn)", "Olay"], [
    (stamp(r"C1 MUTEX R0\(A\) acquired"), "C1, A tamponunun kilidini aldı; C2, B tamponunun kilidini aldı."),
    (stamp(r"C1 WAIT mutex"), "C2 A kilidini, C1 B kilidini beklemeye başladı; çevrim oluştu."),
    (stamp(r"P1 WAIT mutex"), "Dört üretici aynı iki kilit için beklemeye başladı."),
    (stamp("DEADLOCK DEADLOCK"), "İzleyici çevrimi buldu ve C1 → C2 → C1 beklemesini bildirdi."),
    (stamp("MONITOR CONTENTION"), f"Çekişme raporu: {blocked3[1]} iş parçacığı mutex, {blocked3[2]} iş parçacığı boş tampon bekliyor."),
    (stamp(r"C1 MUTEX R0\(A\) released"), "Süre doldu; kilitler bırakıldı ve program temiz biçimde sonlandı."),
], [80, AW-80], pad=4)
finish()

# --- 7. Performans ---------------------------------------------------------

header("6. Performans Değerlendirmesi")
durations = [float(r["elapsed_s"]) for r in results]
lines(f"Tablo 8 ve Tablo 9, beş deneyin terminal çıktılarından alınan değerlerdir. Ölçülen süreler {number(min(durations), 3)} ile {number(max(durations), 3)} saniye arasındadır. Üst sınır, yapılandırmadaki üretici aralıklarından hesaplanan en yüksek üretim hızıdır. Bütün deneyler hatasız sonlanmış ve veri korunumu denetiminden geçmiştir. Deney 2'de üretim ile tüketim arasındaki 2 öğelik fark, süre dolduğunda tamponda kalan öğelerdir.")
assert int(r2_["produced"]) - int(r2_["final"]) == int(r2_["remaining"]) == 2
table("<b>Tablo 8.</b> Üretim, tüketim ve verim", ["Deney", "Üretilen", "Son tüketim", "Aktarılan", "Verim (öğe/sn)", "Üst sınır (öğe/sn)", "Ulaşılan oran"], [
    (f"{i+1}. {NAMES[i]}", number(r["produced"]), number(r["final"]), number(r["transferred"]), number(thr[i], 2), number(limits[i]), "%" + number(100*thr[i]/limits[i], 1)) for i, r in enumerate(results)],
    [138, 58, 58, 62, 60, 62, AW-438])
table("<b>Tablo 9.</b> Bekleme ve kilitlenme ölçümleri", ["Deney", "Bekleme olayı", "Ortalama bekleme (ms)", "Toplam bloke süre (sn)", "Kilitlenme", "Kilitlenme / dk"], [
    (f"{i+1}. {NAMES[i]}", number(r["wait_events"]), number(r["average_wait_ms"], 3), number(r["blocked_s"], 3), r["deadlocks"], number(r["deadlocks_per_min"], 3)) for i, r in enumerate(results)],
    [138, 62, 84, 84, 66, AW-434])
sub("6.1 Verim")
label_w, value_w, step = 142, 52, 24
barmax = AW-label_w-value_w
for i, v in enumerate(thr):
    yy = y-15-i*step
    txt(M, yy+3, f"{i+1}. {NAMES[i]}", size=9, color=INK)
    c.setStrokeColor(LINE); c.setLineWidth(1); c.line(M+label_w, yy-5, M+label_w, yy+19)
    bar(M+label_w, yy, barmax*v/max(thr), 13, CHART)
    txt(M+label_w+barmax*v/max(thr)+6, yy+3, number(v, 2), "DVB", 8.5, INK)
y -= 15+4*step+14
caption("<b>Şekil 4.</b> Deneylere göre verim (öğe/sn). Deney 3'teki sıfır değeri bilerek oluşturulan kilitlenmenin sonucudur.", 9)
lines(f"Şekil 4'te en yüksek verim, en çok üreticinin çalıştığı Deney 2'dedir. Deney 1'e göre üretici ve tüketici sayısı beş katına çıkmış, verim de {number(thr[1]/thr[0], 2)} katına yükselmiştir. Bu iki deneyde tampon kapasitesi de farklı olduğundan (6 ve 20), artış yalnızca iş parçacığı sayısına bağlanamaz.")
lines(f"Deney 3'te bütün iş parçacıkları kilitlenme nedeniyle durduğu için hiç öğe üretilememiştir. {len(threads[3])} iş parçacığının her biri yalnızca bir kez, yaklaşık 60 saniye beklemiştir; {number(r3_['average_wait_ms'], 0)} ms'lik ortalama bekleme bundan kaynaklanır.")
finish()

header("6. Performans Değerlendirmesi (devam)", outline=False)
sub("6.2 Verimi sınırlayan etken")
lines("Bir öğe ancak üretildikten sonra tüketilebilir; bu yüzden verim, üreticilerin toplam hızını aşamaz. Örneğin Deney 4'te 50 ms aralıkla çalışan 4 üretici saniyede en çok 80 öğe üretebilir. Tablo 8'in son iki sütunu bu üst sınırı ve ölçülen verimin sınıra oranını gösterir.")
assert limits[3] == 80
ok = [100*thr[i]/limits[i] for i in (0, 1, 3, 4)]
lines(f"Kilitlenmeyen dört deneyde verim, üst sınırın %{number(min(ok), 1)} ile %{number(max(ok), 1)} arasındaki bölümüne ulaşmıştır. Aradaki küçük farkın beklenen nedeni, her turda uyku süresine kilit alma, günlüğe yazma ve zamanlayıcı gecikmesinin eklenmesidir. Sonuç olarak bu deneylerde sistemi sınırlayan, senkronizasyon maliyeti değil üretim hızıdır.")
sub("6.3 Kim bekliyor?")
lines("Şekil 5, bir üreticinin ve bir tüketicinin çalışma süresinin ortalama yüzde kaçını bloke geçirdiğini gösterir. Aktarıcılar tüketicilere dahildir. Tablo 10 aynı verinin iş parçacığı başına en az, en çok ve ortalama değerlerini verir.")
c.setFillColor(CHART); c.rect(M+label_w, y-9, 9, 9, stroke=0, fill=1)
txt(M+label_w+14, y-8, "Üretici", size=9)
c.setFillColor(ORANGE); c.rect(M+label_w+76, y-9, 9, 9, stroke=0, fill=1)
txt(M+label_w+90, y-8, "Tüketici", size=9)
y -= 17
for i in range(5):
    yy = y-24-i*32
    txt(M, yy+8, f"{i+1}. {NAMES[i]}", size=9, color=INK)
    c.setStrokeColor(LINE); c.setLineWidth(1); c.line(M+label_w, yy-5, M+label_w, yy+27)
    for k, (prefix, color) in enumerate([("P", CHART), ("C", ORANGE)]):
        v = share(i+1, prefix)
        by = yy+12-k*12
        bar(M+label_w, by, barmax*v/100, 10, color)
        txt(M+label_w+barmax*v/100+6, by+2, "%" + number(v, 1), "DVB", 8, INK)
y -= 24+4*32+14
caption("<b>Şekil 5.</b> Çalışma süresinin bloke geçen ortalama yüzdesi.", 9)
table("<b>Tablo 10.</b> İş parçacığı başına bloke olma süresi", ["Deney", "İş parçacığı", "En az (sn)", "En çok (sn)", "Ortalama (sn)"], [
    (f"{i}. {NAMES[i-1]}", len(t), number(min(v), 3), number(max(v), 3), number(sum(v)/len(v), 3))
    for i, t in threads.items() for v in [[x[3] for x in t]]], [160, 84, 84, 84, AW-412], pad=4)
moved = int(r5_["transferred"])
into_b = sum(x[2] for x in threads[5] if x[0] in ("C1", "C2"))
out_b = sum(x[2] for x in threads[5] if x[0] in ("C3", "C4", "C5", "C6", "C7", "C8"))
assert into_b == out_b and into_b+out_b == moved
lines(f"<b>Deney 4:</b> Tüketiciler saniyede 1.000 öğe işleyebilecekken üreticiler en çok {number(limits[3])} öğe üretir. Bu yüzden tüketiciler sürenin ortalama %{number(share(4, 'C'), 1)} kadarını boş tampon bekleyerek geçirir, üreticiler ise neredeyse hiç beklemez. Darboğaz üretimdedir.")
lines(f"<b>Deney 5:</b> Kapanışa kadar {number(moved)} aktarım yapılmıştır: A'dan B'ye {number(into_b)}, B'den A'ya yine {number(out_b)}. Bir öğe sistemden çıkmadan önce ortalama {number(moved/int(r5_['produced']), 2)} kez aktarılmıştır. Veri akışı döngüsel olduğu hâlde kilitlenme oluşmamıştır; çünkü yalnızca A'yı tüketen C9 ve C10, öğeleri döngüden sürekli çıkarır.")
finish()

# --- 9. Sonuç --------------------------------------------------------------

header("7. Sonuç")
lines("Projede; üretici, tüketici ve aktarıcı iş parçacıklarını sınırlı tamponlar üzerinde güvenle çalıştıran, davranışını günlüğe yazan ve kilitlenmeyi kendisi tespit eden bir simülatör geliştirilmiştir. Deneylerden çıkan temel sonuçlar şunlardır:")
lines(f"<b>•  Veri bütünlüğü korunmuştur.</b> Beş deneyin hiçbirinde öğe kaybolmamış veya çoğalmamıştır.", gap=5)
lines(f"<b>•  Kilitlenme tespiti çalışmaktadır.</b> Deney 3'teki kilitlenme bulunmuş ve 60 saniye sürmesine rağmen yalnızca {r3_['deadlocks']} kez sayılmıştır. Diğer dört deneyde yanlış alarm oluşmamıştır.", gap=5)
lines("<b>•  Verimi üretim hızı belirlemiştir.</b> Kilitlenmeyen deneylerde verim, üretim hızının üst sınırına çok yakındır.", gap=5)
lines("<b>•  Döngüsel veri akışı tek başına kilitlenme değildir.</b> Döngüden öğe çıkaran bir tüketici olduğu sürece sistem ilerleyebilir (Deney 5).", gap=10)
sub("7.1 Doğrulama")
lines("Deneylerin yanında otomatik testler de çalıştırılmış ve hepsi başarıyla geçmiştir. Tablo 11 testlerin kapsamını özetler.")
table("<b>Tablo 11.</b> Otomatik testler ve denetimler", ["Alan", "Doğrulanan davranış"], [
    ("Tampon", "FIFO sırası, dairesel dönüş, dolu/boş tamponda beklemenin iptali, 10.000 öğenin eşzamanlı ve doğru aktarımı."),
    ("İş parçacıkları", "12.000 benzersiz öğenin kayıpsız ve tekrarsız aktarımı, aktarma zinciri, zıt sıralı kilitlerin güvenle bırakılması."),
    ("Yapılandırma", "Sıralı ve karışık satırlar, Deney 5 bağlantıları, 12 hatalı dosyanın reddedilmesi."),
    ("Günlük ve izleme", "400 eşzamanlı satırın eksiksiz yazılması, kilit sahipliğinin doğruluğu."),
    ("Kilitlenme", "Mutex ve kapasite çevrimlerinin birer kez sayılması, çıkışı olan döngüde yanlış alarm verilmemesi."),
    ("Bellek ve yarış", "Testler adres, tanımsız davranış ve yarış durumu denetleyicileriyle (sanitizer) hatasız tamamlanmıştır. Tampon testinde Valgrind bellek sızıntısı bulmamıştır."),
], [112, AW-112])
sub("7.2 Sınırlılıklar")
lines("Sonuçlar tek bir ortamda yapılan birer koşuya dayanır; farklı donanımda sayılar değişebilir. Günlüğe yazma işlemi de ölçülen sürelere küçük bir maliyet ekler. İzleyici 20 ms aralıkla örnek aldığı için daha kısa süren beklemeleri göremeyebilir; kalıcı kilitlenmeler ise bu durumdan etkilenmez. CPU kullanımı ölçülmemiştir ve program bulduğu kilitlenmeyi kendiliğinden çözmez.")
sub("7.3 Olası geliştirmeler")
lines("İleride deneylerin birkaç kez yinelenip ortalama ve sapmanın verilmesi, CPU kullanımının ölçülmesi ve tespit edilen kilitlenmenin otomatik olarak çözülmesi eklenebilir.")
notice("<b>Kaynaklar:</b> Sakarya Üniversitesi Bilgisayar Mühendisliği Bölümü, 2026-2027 Güz İşletim Sistemleri Dersi Projesi yönergesi. Ölçümler: projenin logs klasöründeki beş deney çıktısı ve bunlardan türetilen sonuç tablosu.")
finish()

assert page == TOTAL_PAGES
c.save()
print(out, os.path.getsize(out))
