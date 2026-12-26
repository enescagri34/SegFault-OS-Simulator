"""Deney logları/CSV üzerinden 9 sayfalık teknik PDF üretir."""
from pathlib import Path
import csv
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
with (ROOT / "logs/experiment_results.csv").open() as f:
    results = list(csv.DictReader(f))
assert len(results) == 5
NAMES = ["Düşük yük", "Yüksek yük", "Kilitlenme", "Darboğaz", "Döngüsel bağımlılık"]
for font, filename in [("DVS", "DejaVuSans.ttf"), ("DVB", "DejaVuSans-Bold.ttf")]:
    pdfmetrics.registerFont(TTFont(font, "/usr/share/fonts/truetype/dejavu/" + filename))
pdfmetrics.registerFontFamily("DVS", normal="DVS", bold="DVB", italic="DVS", boldItalic="DVB")

W, H = A4
M = 49
AW = W - 2*M
NAVY = colors.HexColor("#18344b")
BLUE = colors.HexColor("#206786")
TEAL = colors.HexColor("#087f79")
GRAY = colors.HexColor("#4d5c68")
LIGHT = colors.HexColor("#eaf2f5")
LINE = colors.HexColor("#d0dfe4")
DANGER = colors.HexColor("#a23f36")
INK = colors.HexColor("#202c37")
WHITE = colors.white

body = ParagraphStyle("body", fontName="DVS", fontSize=10.4, leading=15.5, textColor=INK)
small = ParagraphStyle("small", fontName="DVS", fontSize=9, leading=13.2, textColor=GRAY)
cell = ParagraphStyle("cell", fontName="DVS", fontSize=8.4, leading=11.8, textColor=INK)
cellhead = ParagraphStyle("head", fontName="DVB", fontSize=8.1, leading=11.2, textColor=WHITE)
center = ParagraphStyle("center", parent=body, alignment=1)
out = ROOT/"docs/REPORT.pdf"
c = canvas.Canvas(str(out), pagesize=A4, pageCompression=1)
c.setTitle("SegFault OS Simulator - Teknik Rapor")
c.setAuthor("Segmentation Fault")
y = H - 62
page = 0

def txt(x, yy, value, font="DVS", size=10, color=INK):
    c.setFont(font, size); c.setFillColor(color); c.drawString(x, yy, value)

def lines(value, style=body, gap=12):
    global y
    p = Paragraph(value, style)
    _, h = p.wrap(AW, 1000)
    if y-h < 48: raise RuntimeError(f"Page {page}: content overflow ({y-h})")
    p.drawOn(c, M, y-h)
    y -= h+gap

def sub(heading):
    global y
    y -= 5
    txt(M, y-13, heading, "DVB", 12, BLUE)
    y -= 23

def table(headers, rows, widths, gap=15):
    global y
    data = [[Paragraph(escape(str(v)), cellhead) for v in headers]]
    data += [[Paragraph(escape(str(v)), cell) for v in row] for row in rows]
    t = Table(data, colWidths=widths, hAlign="LEFT", repeatRows=1)
    t.setStyle(TableStyle([
       ("BACKGROUND", (0,0), (-1,0), NAVY),
       ("ROWBACKGROUNDS", (0,1), (-1,-1), [WHITE, LIGHT]),
       ("VALIGN",(0,0),(-1,-1),"TOP"),
       ("TOPPADDING",(0,0),(-1,-1),7), ("BOTTOMPADDING",(0,0),(-1,-1),7),
       ("LEFTPADDING",(0,0),(-1,-1),7), ("RIGHTPADDING",(0,0),(-1,-1),7),
       ("LINEBELOW",(0,0),(-1,0),0.7,BLUE),
       ("LINEBELOW",(0,1),(-1,-1),0.35,LINE),
    ]))
    _, h = t.wrap(AW, 1000)
    if y-h < 45: raise RuntimeError(f"Table overflow on page {page}")
    t.drawOn(c, M, y-h)
    y -= h + gap

def notice(value, fill=LIGHT):
    global y
    p = Paragraph(value, small)
    _, h = p.wrap(AW-24, 1000)
    if y-h-20 < 55: raise RuntimeError("Notice overflow")
    c.setFillColor(fill); c.roundRect(M, y-h-20, AW, h+20, 6, stroke=0, fill=1)
    p.drawOn(c,M+12,y-h-10); y -= h+32

def header(title, kicker):
    global y, page
    page += 1
    c.setFillColor(NAVY); c.rect(0,H-8,W,8,fill=1,stroke=0)
    txt(M,H-38,"SAKARYA ÜNİVERSİTESİ  |  BİLGİSAYAR MÜHENDİSLİĞİ", "DVB",8,GRAY)
    txt(M,H-77,kicker,"DVB",10,TEAL)
    txt(M,H-108,title,"DVB",21,NAVY)
    c.setStrokeColor(LINE); c.line(M,H-124,W-M,H-124)
    y=H-143

def finish():
    c.setStrokeColor(LINE); c.line(M,39,W-M,39)
    txt(M,24,"Segmentation Fault  ·  İşletim Sistemleri Dersi",size=8,color=GRAY)
    c.setFont("DVB",8);c.setFillColor(GRAY);c.drawRightString(W-M,24,f"{page} / 9")
    if y<42: raise RuntimeError("Page footer collision")
    c.showPage()

def node(x, yy, ww, hh, top, bottom="", fill=LIGHT):
    c.setFillColor(fill);c.setStrokeColor(LINE);c.roundRect(x,yy,ww,hh,6,stroke=1,fill=1)
    c.setFillColor(NAVY);c.setFont("DVB",10);c.drawCentredString(x+ww/2,yy+hh/2+(4 if bottom else -3),top)
    if bottom:
        c.setFillColor(GRAY);c.setFont("DVS",8);c.drawCentredString(x+ww/2,yy+hh/2-10,bottom)

def arrow(x1,y1,x2,y2,label=None,col=TEAL):
    import math
    c.setStrokeColor(col);c.setFillColor(col);c.setLineWidth(1.4)
    c.line(x1,y1,x2,y2)
    angle=math.atan2(y2-y1,x2-x1)
    p=c.beginPath();p.moveTo(x2,y2)
    p.lineTo(x2-7*math.cos(angle-0.45),y2-7*math.sin(angle-0.45))
    p.lineTo(x2-7*math.cos(angle+0.45),y2-7*math.sin(angle+0.45))
    p.close();c.drawPath(p,fill=1,stroke=0)
    if label: txt((x1+x2)/2-5,(y1+y2)/2+5,label,size=7.8,color=col)

def number(value, decimals=0):
    n=float(value)
    return f"{n:,.{decimals}f}".replace(",","_").replace(".",",").replace("_",".")

# 1. Kapak
page=1
c.setFillColor(NAVY);c.rect(0,H-18,W,18,fill=1,stroke=0)
txt(M,H-90,"SAKARYA ÜNİVERSİTESİ","DVB",16,NAVY)
txt(M,H-115,"Bilgisayar Mühendisliği Bölümü",size=12,color=GRAY)
txt(M,H-137,"2026-2027 Güz Dönemi • İşletim Sistemleri",size=11,color=GRAY)
c.setFillColor(BLUE);c.rect(M,H-174,AW,3,fill=1,stroke=0)
txt(M,H-239,"SegFault OS Simulator","DVB",28,NAVY)
txt(M,H-277,"Çok İş Parçacıklı Kaynak Yönetimi","DVB",18,BLUE)
txt(M,H-303,"ve Kilitlenme Analizi","DVB",18,BLUE)
txt(M,H-342,"TEKNİK RAPOR","DVB",12,TEAL)
c.setFillColor(LIGHT);c.roundRect(M,H-541,AW,156,9,stroke=0,fill=1)
txt(M+19,H-410,"GRUP: SEGMENTATION FAULT","DVB",11,NAVY)
for i,name in enumerate(["Enes Çağrı Çalışkan","Zeynep Uludağ","Erdem Akkaya"]):
    txt(M+19,H-442-i*27,name,"DVS",13,INK)
txt(M,H-596,"Aralık 2026",size=11,color=GRAY)
txt(M,H-622,"C • POSIX Threads • Mutex • Semaphore • GNU Make",size=10,color=GRAY)
y=H-650
finish()

# 2. Giriş
header("1. Giriş","PROBLEM VE AMAÇ")
lines("Bu proje, işletim sistemlerinde kullanılan eşzamanlılık ve kaynak yönetimi ilkelerini uygulamalı olarak araştırmak amacıyla geliştirilmiştir. Bir işletim sistemi yazmak yerine, birden fazla üretici ve tüketici iş parçacığının paylaşılan sınırlı tamponlar üzerinde çalıştığı, gözlemlenebilir bir simülasyon geliştirilmiştir.")
sub("1.1 Problem tanımı")
lines("Üreticiler belirli aralıklarla tamsayı üretir, tüketiciler veri alır ve işlem süresini bekleyerek simüle eder. Bazı tüketiciler, işlenen öğeleri başka bir tampona aktarabilir. Paylaşılan dizinin eşzamanlı güncellenmesi; veri kaybı, sıra bozulması ve yarış durumu riski taşır. Kapasite sınırı ile kaynak kilitleri farklı türde beklemelere neden olur.")
sub("1.2 Hedefler")
table(["Hedef","Uygulamadaki karşılığı"], [
("Eşzamanlı çalışma","POSIX pthread ile üretici, tüketici ve aktarıcı iş parçacıkları."),
("Güvenli veri erişimi","FIFO dairesel tampon, mutex ve boş/dolu hücre semaforları."),
("Gözlemlenebilirlik","Zaman damgalı olay günlüğü ve thread/kaynak durumları."),
("Kilitlenme analizi","Tutarlı snapshot üzerinden Wait-for Graph, çevrim tespiti ve çizge indirgeme."),
("Performans","Saniyede nihai tüketim, ortalama bekleme, bloke süreleri, kilitlenme sıklığı.")], [143,AW-143])
notice("Çalışma kapsamı: C/POSIX uygulaması, yapılandırma dosyasıyla yönetilen beş ayrı 60 saniyelik deney, gerçek terminal çıktıları ve sonuçların karşılaştırılması. CPU kullanımı isteğe bağlı metrik olarak ölçülmemiştir.")
finish()

# 3. Tasarım
header("2. Tasarım yaklaşımı","MİMARİ VE YAŞAM DÖNGÜSÜ")
lines("Uygulama modüler C kaynaklarından oluşur. Ana program yapılandırma, kaynak oluşturma, çalışma süresi, iş parçacıklarının başlatılması ve temizliğini yönetir. Her tampon dinamik kapasiteye sahip bağımsız bir FIFO kuyruğudur.")
# architecture diagram
dy=y-112
node(M,dy+68,130,38,"Yapılandırma","t, tampon, bağlantılar")
node(M+184,dy+68,130,38,"Ana program","başlat / durdur")
node(M+368,dy+68,AW-368,38,"İş parçacıkları","P / C / aktarıcı")
arrow(M+130,dy+87,M+184,dy+87)
arrow(M+314,dy+87,M+368,dy+87)
node(M,dy,130,38,"Metrikler","sayaç ve süreler")
node(M+184,dy,130,38,"İzleme","durum / sahiplik")
node(M+368,dy,AW-368,38,"Tamponlar","FIFO + senkronizasyon")
arrow(M+432,dy+68,M+432,dy+38)
arrow(M+368,dy+19,M+314,dy+19)
arrow(M+184,dy+19,M+130,dy+19)
y=dy-17
lines("Şekil 1. Yapılandırmadan çalışma zamanına ve gözlem katmanına veri akışı.",small,8)
sub("2.1 Yapılandırma ayrıştırması")
lines("Tampon bildirimi, çalışma süresi, üretici/tüketici bağlantıları ve milisaniye cinsinden süreler ayrıştırılır. Bildirimlerin farklı sıralarda bulunması, boş satırlar ve yorumlar desteklenir. Tekrarlı tanım, eksik zamanlama, geçersiz bağlantı, sıfır kapasite ve hatalı sayı reddedilir.")
sub("2.2 Yaşam döngüsü")
lines("Önce tamponlar, loglama, metrikler ve izleme başlatılır. Ardından izleyici ve işçiler oluşturulur. Süre dolduğunda veya sonlandırma sinyali alındığında ortak atomik durdurma bayrağı ayarlanır. İşçiler birleştirildikten sonra mutex/semafor ve dinamik bellek kaynakları serbest bırakılır. Hücre rezervasyonu iptal edilirse semafor geri verilir.")
notice("Veri korunumu kontrolü: harici üretim = nihai tüketim + tamponlarda kalan öğeler + kapanışta aktarıcıda bulunan öğeler. İç aktarım, yeni harici üretim gibi sayılmaz.")
finish()

# 4. Sync
header("3. Senkronizasyon tasarımı","SINIRLI TAMPON VE KRİTİK BÖLGE")
lines("Dairesel tamponda okuma ve yazma indeksleri kapasiteye göre modüler şekilde güncellenir. Sayaç ve dizi işlemleri aynı mutex ile korunur. Başlangıçta boş hücre semaforu kapasiteye, dolu hücre semaforu sıfıra ayarlanır.")
table(["Üretici","Tüketici"], [
("Boş hücre semaforundan izin alır.","Dolu hücre semaforundan izin alır."),
("Mutex'i alır; öğeyi tail konumuna yazar.","Mutex'i alır; head konumundaki öğeyi okur."),
("Tail ve sayaç güncellenir; kilit bırakılır.","Head ve sayaç güncellenir; kilit bırakılır."),
("Dolu hücre semaforuna izin iade edilir.","Boş hücre semaforuna izin iade edilir.")], [AW/2,AW/2])
dy=y-66
# buffer cells
for i in range(6):
    x=M+i*56
    c.setFillColor(LIGHT if i<3 else WHITE);c.setStrokeColor(LINE)
    c.rect(x,dy+13,52,38,stroke=1,fill=1)
    c.setFont("DVB",13);c.setFillColor(NAVY)
    c.drawCentredString(x+26,dy+27,str(10*(i+1)) if i<3 else "-")
txt(M+350,dy+38,"count = 3","DVB",10,INK)
txt(M+350,dy+20,"empty = 3, full = 3",size=8.5,color=GRAY)
txt(M,dy,"head = 0",size=8.5,color=TEAL)
txt(M+168,dy,"tail = 3",size=8.5,color=TEAL)
y=dy-13
lines("Şekil 2. Kapasitesi 6 olan örnek tamponun kararlı durumdaki semafor değerleri.",small,7)
sub("3.1 Bekleme ve iptal")
lines("Semafor beklemesi zaman sınırlı denemelerle, mutex beklemesi kısa aralıklı trylock ile gerçekleştirilir. Bu sayede bir işçi, simülasyon sona erdiğinde sonsuza kadar bloke olmaz. Normal veri işleme uykusu boyunca mutex tutulmaz. Aktarıcı, giriş tamponunu bıraktıktan sonra çıkış tamponuna erişir. Üretim aralığı ve işlem süresi, milisaniye çözünürlüklü uyku çağrısıyla uygulanır.")
sub("3.2 Senkronizasyonun günlükten doğrulanması")
lines("Kilit alma, üretim/tüketim ve kilit bırakma olayları mutex tutulurken kaydedilir. Bu nedenle günlükteki sıra, tamponda gerçekleşen sırayla aynıdır: bir mutex'in aynı anda tek sahibi görünür ve hiçbir öğe eklenmeden önce tüketilmiş görünmez. Testler bu iki koşulu günlük üzerinden denetler.")
notice("Semaforların kapasiteyi yönetmesi ve mutex'in kritik bölgeyi koruması farklı sorumluluklardır. Tüm tamponlarda aynı sıra uygulanır: önce hücre izni, sonra mutex. Yapay kilitlenme modu bunun dışında, yalnızca deney 3 için özel ve kontrollü bir senaryodur.")
finish()

# 5. Deadlock
header("4. Kilitlenme tespit yöntemi","WAIT-FOR GRAPH")
lines("İzleyici, gerçek mutex sahipliği ile thread durumlarını aynı izleme kilidi altında kayıt altına alır. Snapshot mekanizması alınan tabloyu tutarlı olarak kopyalar ve tampon mutex'lerine erişmez. Böylece kendi izleme işlemi uygulama kaynaklarını bloke etmez.")
dy=y-115
node(M+26,dy+65,153,43,"C1","R0 sahibi")
node(M+AW-179,dy+65,153,43,"C2","R1 sahibi")
arrow(M+180,dy+91,M+AW-182,dy+91,None,DANGER)
arrow(M+AW-182,dy+73,M+180,dy+73,None,DANGER)
txt(M+190,dy+96,"R1 bekleniyor",size=8,color=DANGER)
txt(M+190,dy+56,"R0 bekleniyor",size=8,color=DANGER)
node(M+26,dy,153,35,"R0 = A")
node(M+AW-179,dy,153,35,"R1 = B")
arrow(M+102,dy+35,M+102,dy+65,None,TEAL)
arrow(M+AW-102,dy+35,M+AW-102,dy+65,None,TEAL)
y=dy-14
lines("Şekil 3. Deney 3 için WFG çevrimi: C1, C2'nin; C2, C1'in tuttuğu mutex'i bekler.",small,8)
sub("4.1 Algoritma")
lines("Her bloke mutex bekleyicisi için, beklediği kaynağın mevcut sahibi ile bir yönlü kenar oluşturulur. Her düğümün en fazla bir çıkış kenarı vardır. Renk tabanlı yol taramasında aktif yol üzerindeki düğüme tekrar ulaşılması çevrim olarak değerlendirilir. Bu taramanın zaman ve alan maliyeti işçi/kaynak sayısıyla doğrusal büyür.")
sub("4.2 Tampon kapasitesinden doğan kilitlenme")
lines("Aktarıcılar bir döngü oluşturuyorsa (C1: A'dan B'ye, C2: B'den A'ya) iki tampon da dolduğunda hiçbir mutex tutulmadan herkes birbirini bekleyebilir. Bir tamponu birden çok işçi açabileceğinden burada tek kenarlı çizge yetmez; çizge indirgeme uygulanır. İlerleyebilen bir işçinin sona erdirebileceği beklemeler tekrar tekrar elenir. Geriye yalnızca birbirini bekleyen işçiler kalırsa ve durumları 500 ms boyunca hiç değişmezse kilitlenme bildirilir.")
sub("4.3 Bildirim ve kaynak çekişmesi")
lines("Aynı çevrim peş peşe snapshot'larda devam ediyorsa tekrar sayılmaz; önceki çevrimin kenarlarıyla karşılaştırılır. Yeni çevrim, işçi ve tampon adlarıyla terminale, olay günlüğüne ve metrik sayacına yazılır. Ayrıca saniyede bir bloke işçiler bekleme nedenine göre sayılır; bekleyeni olan her mutex için sahibi ve bekleyenleri listelenir.")
notice("Hiç üreticisi olmayan bir tamponu beklemek gibi döngü içermeyen açlık durumları kilitlenme sayılmaz. Mutex çevrimi sürerken oluşan tampon beklemeleri onun sonucu olduğundan ayrı bir kilitlenme olarak sayılmaz.")
finish()

# 6. Experiments
header("5. Deneyler","PARAMETRELER VE ÖLÇÜM YÖNTEMİ")
lines("Yönergedeki beş deney aynı ortamda (Debian 13 sanal makinesi, 4 sanal çekirdek, gcc 14.2) arka arkaya, her biri 60 saniye olarak çalıştırılmıştır. Her koşu ayrı yapılandırma ve olay günlüğü kullanır; tümü kapanışta veri korunumunu sınar. İş parçacığı sayıları ve aralıklar aşağıdaki tablodadır.")
table(["Deney","Üretici sayı / ms","Tüketici sayı / ms","Tampon","Özel durum"],[
("1. Düşük yük","2 / 10","2 / 10","A[6]","Temel FIFO"),
("2. Yüksek yük","10 / 10","10 / 10","A[20]","Yoğun eşzamanlılık"),
("3. Kilitlenme","4 / 10","5 / 10","A[5], B[5]","İki ters yönlü aktarıcı"),
("4. Darboğaz","4 / 50","10 / 10","A[5]","Üretim yavaş"),
("5. Döngüsel bağımlılık","2 / 100","10 / 10","A[5], B[5]","2 A→B, 6 B→A, 2 A tüketici")],[112,88,88,84,AW-372])
sub("5.1 Metriklerin tanımı")
table(["Metrik","Hesaplama / birim"],[
("Verim","Nihai tüketilen öğe / geçen saniye; birim öğe/sn."),
("Ortalama bekleme","Toplam gerçek bloke bekleme süresi / bekleme olayı; ms."),
("Bloke olma süresi","Her thread'in mutex/semafor beklemelerinin toplamı; sn. Toplam eşzamanlı süreler, duvar süresini aşabilir."),
("Kilitlenme sıklığı","Farklı/yeni çevrim sayısı / geçen süre (dakika); olay/dk."),
("İşleme verimi","Nihai tüketim ve aktarıcı pop'ları toplamı / saniye; ek ölçüm.")],[141,AW-141])
notice("Ölçümler monotonik saat kullanır. Normal üretim/işleme uykusu, bekleme metriğine katılmaz. Gerçek bloke olayları kapanış sırasında iptal edilse de ölçülür. Tam olay günlükleri yeniden üretilebilir; repoda terminal özetleri ve olay örnekleri tutulur.")
finish()

# 7. Results
header("6. Performans değerlendirmesi","GERÇEK DENEY SONUÇLARI")
lines("Aşağıdaki değerler deneylerin terminal çıktılarından alınmış, görsel sunum için yuvarlanmıştır. Tüm deneyler temiz şekilde sonlanmış ve öğe korunumu kontrolünden geçmiştir.")
table(["Deney","Süre (sn)","Üretim","Nihai tüketim","Verim (öğe/sn)","Aktarım"],[
(i+1,number(r["elapsed_s"],3),number(r["produced"]),number(r["final"]),number(r["throughput_items_s"],2), number(r["transferred"])) for i,r in enumerate(results)],[52,81,81,91,105,AW-410])
table(["Deney","Bekleme olayı","Ort. bekleme (ms)","Toplam bloke (sn)","Deadlock","Olay/dk"],[
(i+1,number(r["wait_events"]),number(r["average_wait_ms"],3),number(r["blocked_s"],3),r["deadlocks"],number(r["deadlocks_per_min"],3)) for i,r in enumerate(results)],[52,91,109,105,65,AW-422])
sub("6.1 Nihai çıktı verimi")
# five direct-labelled bars
vals=[float(r["throughput_items_s"]) for r in results]
maxv=max(vals) or 1
barmax=AW-182
for i,v in enumerate(vals):
    yy=y-18-i*33
    txt(M,yy+4,f"D{i+1}  {NAMES[i]}",size=9,color=GRAY)
    bx=M+146
    c.setFillColor(LIGHT);c.roundRect(bx,yy,barmax,15,3,stroke=0,fill=1)
    if v:
        c.setFillColor(TEAL if i!=1 else BLUE);c.roundRect(bx,yy,barmax*v/maxv,15,min(3,barmax*v/maxv/2),stroke=0,fill=1)
    c.setFont("DVB",8);c.setFillColor(INK);c.drawRightString(W-M,yy+4,number(v,1))
y-=180
lines("Şekil 4. Her deneyde saniyede nihai tüketilen öğe. Deney 3'te sıfır çıktı, kasıtlı kilitlenmenin sonucudur.",small)
finish()

# 8. Analysis
header("6. Performans değerlendirmesi","BEKLEME VE KARŞILAŞTIRMA")
sub("6.2 Bekleme süreleri ve ölçeklenme")
r1,r2,r3,r4,r5=results
ratio=float(r2["throughput_items_s"])/max(float(r1["throughput_items_s"]),0.001)
lines(f"Deney 1'de nihai çıktı {number(r1['throughput_items_s'],2)} öğe/sn iken deney 2'de {number(r2['throughput_items_s'],2)} öğe/sn ölçülmüştür. İşçi sayısının 4'ten 20'ye çıkarılmasıyla çıktı yaklaşık {number(ratio,2)} katına yükselmiştir. Tampon kapasitesi de değiştiğinden bu fark yalnızca thread sayısından kaynaklanmış olarak yorumlanamaz.")
lines(f"Deney 4'te harici üreticinin 50 ms aralığı, tüketicilerin 10 ms aralığına göre daha yavaştır. Ortalama bekleme {number(r4['average_wait_ms'],2)} ms, sistem çıktısı {number(r4['throughput_items_s'],2)} öğe/sn olmuştur. Bu, üretim hızının nihai verim üzerinde sınır oluşturduğunu gösterir.")
lines(f"Deney 5'te {number(r5['transferred'])} başarılı iç aktarım kaydedilmiştir. Nihai verim {number(r5['throughput_items_s'],2)} öğe/sn, iç pop'ları da içeren işleme verimi {number(r5['processing_items_s'],2)} öğe/sn'dir. Döngüsel veri akışı tek başına kilitlenme anlamına gelmez: A tamponunu yalnızca tüketen iki işçi döngüyü sürekli boşaltır. Koşuda {r5['deadlocks']} kilitlenme tespit edilmiştir.")
sub("6.3 İşçi başına bloke süreleri")
thread_rows=[]
for i in range(1,6):
    log=(ROOT/"logs"/f"experiment{i}.log").read_text()
    values=[float(v) for v in re.findall(r"^THREAD .+ blocked_ms=([0-9.]+)$",log,re.M)]
    assert len(values)==[4,20,9,14,12][i-1]
    thread_rows.append((i,len(values),number(min(values)/1000,3),number(max(values)/1000,3),number(sum(values)/1000/len(values),3)))
table(["Deney","İşçi","En az (sn)","En çok (sn)","İşçi ort. (sn)"],thread_rows,[75,70,112,112,AW-369])
notice("Toplam bloke süreleri eşzamanlı işçilerin ayrı sürelerinin toplamıdır; örneğin 9 işçinin 60 saniye beklemesi yaklaşık 540 işçi-saniyesi oluşturabilir. Bu metrik duvar saati ile doğrudan karşılaştırılmamalıdır.")
finish()

# 9. Conclusion
header("7. Sonuç","BULGULAR, SINIRLILIKLAR VE YENİDEN ÜRETİM")
lines(f"Deney 3'te program {r3['deadlocks']} gerçek döngüsel mutex beklemesi tespit etmiş ve izleyici aynı kilitlenmeyi tekrarlı biçimde saymamıştır. Ters sırada tutulan iki mutex, süre sonunda durdurma sinyaliyle bırakılmış ve çalışma temiz sonlanmıştır. Gerçek deneyler boyunca nihai tüketim, kalan veri ve kapanıştaki aktarıcı verisi toplamı üretilen öğe sayısına eşittir.")
sub("7.1 Doğrulama")
lines("Tampon FIFO ve dairesel indeks kontrolleri, boş/dolu tampon iptali, 4 üretici ve 4 tüketicinin 12.000 benzersiz öğeyi kayıpsız aktarması, aktarma zinciri, hata durumları ve güvenli durdurma test edilmiştir. Ek takım modülü testleri ayrıştırıcı hata durumlarını, gerçek mutex sahipliğini, 400 eşzamanlı log satırını, mutex ve kapasite kaynaklı kilitlenme tespitini ve kilitlenmeyen döngüsel akışta yanlış alarm verilmediğini kapsar.")
sub("7.2 Sınırlılıklar")
lines("Performans sonuçları bu çalışma ortamındaki tek koşu ölçümleridir; donanım, işletim sistemi zamanlayıcısı ve loglama maliyetinden etkilenir. CPU kullanım ölçümü yapılmamıştır. İzleyici 20 ms aralığında örnek alır; bundan kısa süreli beklemeler snapshot'a yansımayabilir. Metrikler süre sonu iptal gecikmelerini küçük ölçüde kapsayabilir.")
sub("7.3 Teslim ve yeniden üretim")
lines("Kaynak kodları, Makefile, README, beş yapılandırma, terminal özetleri, olay örnekleri ve CSV sonuçları GitHub deposundadır. Deney çalıştırıcısı her koşuyu sırayla yürütür; sonuç ayrıştırıcısı süre, veri korunumu ve kilitlenme sayısını doğrular. Tam loglar yeniden çalıştırılarak elde edilebilir.")
notice("Kaynak: Sakarya Üniversitesi Bilgisayar Mühendisliği, 2026-2027 Güz İşletim Sistemleri Dersi Projesi yönergesi. Ölçüm kaynağı: logs/experiment1.log – logs/experiment5.log ve bunlardan türetilen logs/experiment_results.csv.")
finish()
assert page == 9
c.save()
print(out, os.path.getsize(out))
