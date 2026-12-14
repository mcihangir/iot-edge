# IoT-Edge devir notu · 14 Aralık 2026

**Yeni oturumda ilk iş Network Manager.** Uygulama `applications/iot-edge`, dal `feature/cellular-modem`. Hedef NUCLEO-H563ZI ve Telit LE910C4-WWX (1BC7:1033). Zephyr v4.5.0 tabanı üzerinde `feature/usb-host` dalı, son yerel commit `7575a57773b`. HAL tabanı `c9550199`. Son değişiklikler çalışma ağacında olabilir. Kod başlamadan güncel uygulama ve bağımlılık durumunu kontrol et. Hazır geliştirme ağacına patch serisini tekrar uygulama.

## Bugünkü sınır

- USB Vendor Serial, asenkron UART backend, ECM, STM32 UHC ve HAL üzerinde düzeltmeler yapıldı. Son SIM’siz kayıtta 14 kopma, ilk açılış dahil 15 algılama ve 15 pipe açılışı var. Bus Fault tekrarlanmadı. İki AT RX hatası görüldü. İlk AT komutları bazen yanıtsız. ECM her seferinde DOWN kaldı. Aktif veri ve bellek testi açık.
- SIM varken modülün enerjisini kesip verme sonrasında DHCP ve ARP tamamlanıyor fakat DNS zaman aşımı görüldü. Host disable/enable sonrasında toparlanma gözlendi. Otomatik reset eklenmedi. Aynı terminal testlerini tekrarlamak yerine yeni kanıt topla.
- Uygulamada halen varsayılan arayüz filtresi var. Gözlenen manuel sıra `net iface default 2`, sonra `net dhcpv4 client start 2`. 2 sadece bu karttaki örnek indeks.
- `docs/16_manager_roadmap.md` tasarım kararıdır. Aşağıdaki yönetim özellikleri henüz uygulanmadı.

## Uygulama sırası

1. Network Manager mevcut `struct network_config` değerini `config_get(CONFIG_NETWORK_POLICY, &policy, sizeof(policy))` ile okusun. Ethernet 1, Wi-Fi 2 kapalı, Cellular 3. Küçük sayı öncelikli. NVS değerlerini dikkate al. ECM ve Ethernet’i device kimliğiyle ayır. Wi-Fi donanım ve sürücü desteği ayrıca gerekli.
2. Tüm ilgili arayüz olaylarını kaydet, ardından ilk taramayı yap. Callback yalnızca işi tetiklesin. Tek work item ile varsayılan arayüz, DHCP, adres kaybı, DNS ve gerektiğinde ilgili ARP kaydını yönet. Yeni manager, sürekli polling veya dinamik tahsis ekleme.
3. Öncelikli hat IP almadan çalışan hattı bırakma. DHCP zaman aşımı, geri dönüş, tüm hatların kapalı olması ve aynı IP ile yeniden bağlantıyı kapsa. DNS kaynağının aktif arayüzle uyumunu doğrula.
4. MQTT/TCP kendi socket’lerini kapatıp açsın. Mevcut readiness API’sini koru. Aktif bağlantı nesli değiştiğinde eski DNS ve socket sonuçlarını geçersiz say.
5. Modem Manager mevcut worker içinde AT yanıtını doğrulasın. Sınırlı retry, ATE0, CPIN, SIM yok ve kayıt takibi ekle. Manuel AT ve dahili komutları tek işlem sahibi üzerinden sırala. Kopmada eski işi iptal et.
6. SIM ile DNS arızasını izole et. Sorgu kimliği ve portu üzerinden ECM OUT kabulü, USB tamamlanması, IN cevabı, Zephyr UDP ve resolver adımlarını eşleştir. MQTT `-128` ile özel TCP hedefi `-116` ayrı bulgular.
7. Yüklü ve yüksüz sök/tak, güç döngüsü, kaynak havuzları, FD, stack ve uzun süreli kararlılık testleri. Sonra nihai patch ve dokümanları güncelle.

**Dosyalar.** Tam uygulama bu iki arşivin dışında. Git geçmişinden birebir bağımlılık arşivi için orijinal ağaçta `export_patches.ps1` kullan. Doğrulanmış ZIP oluşmadan yerel Git nesnelerini ve değişiklikleri koru.
