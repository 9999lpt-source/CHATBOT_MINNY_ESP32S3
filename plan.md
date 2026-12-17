# CHAT_BOT MINNY — KẾ HOẠCH, BẢN BÀN GIAO VÀ TIÊU CHÍ NGHIỆM THU
Cập nhật: 2026-12-17
Trạng thái: Đã hoàn thành cụm 4c (VAD + Pre-roll 300 ms), nghiệm thu có điều kiện.
Tiếp theo: 4d — Ghép VAD, Pre-roll và WebSocket.

> NGUYÊN TẮC XUYÊN SUỐT
> “Hiểu đủ sâu để làm đúng. Kiểm thử đủ chắc để tin tưởng. Hoàn thành đủ tốt để đi tiếp.”

## 0. TRIẾT LÝ, VAI TRÒ VÀ QUY TRÌNH HỌC
- MINNY là dự án học tập tạo ra sản phẩm thật. Mục tiêu kép: hệ thống vận hành tin cậy và người phát triển hiểu được kiến trúc, dữ liệu, thuật toán, quyết định kỹ thuật.
- Không có deadline hoàn thành cố định; mốc 20/12 được bỏ. Không suy diễn rằng bỏ deadline đồng nghĩa với được trì hoãn vô hạn.
- Giữ lộ trình từ chặng 1 đến chặng 7, kiến trúc module và nguyên tắc an toàn đã chốt. Chỉ thay đổi thứ tự khi có phụ thuộc kỹ thuật rõ ràng, ghi lại lý do.
- Người học tự viết 100% code lõi (Session, protocol, state machine, wsClient, VAD, micCapture). Người hướng dẫn giải thích, chia nhiệm vụ nhỏ, review code thực, góp ý trọng tâm; không đổ cả module lớn vào một lần. Công cụ thử/HTML portal có thể sao chép.
- Mỗi bước: MỤC TIÊU → GIẢI THÍCH → DỰ ĐOÁN (kèm công thức nếu thích hợp) → TỰ VIẾT → TEST CHỌN LỌC → REVIEW → NGHIỆM THU → GHI NỢ (nếu có). Câu hỏi tự kiểm tra dùng khi giúp hiểu quyết định quan trọng, không rập khuôn.
- Chấm bài trung thực: nói rõ đúng/sai/đúng một phần; phân biệt kết quả đúng với lý do đúng. Khi sai, chỉ ra nguyên nhân và sửa nhận định.
- Chỉ thử phá các tình huống vận hành có ý nghĩa (mất mạng, buffer đầy, nhấn dồn, trạng thái cạnh tranh, sai thứ tự, mất dữ liệu) hoặc để chứng minh một bảo vệ cần thiết. Không kéo dài test vì lỗi cú pháp hiển nhiên hoặc thêm nhiều biến thể không tạo bằng chứng mới.
- Review code đúng phiên bản người học đã push lên GitHub hoặc code họ cung cấp; nếu repo chưa cập nhật phải nói rõ. Khi phân tích log, không lấy timestamp Serial Monitor làm thước đo trễ tuyệt đối.
- Sau MỖI BƯỚC ĐỦ LỚN: cập nhật plan.md và đẩy bản đồng bộ lên cả hai repository. Bước đủ lớn = nghiệm thu một tiểu mốc chức năng (VD: 4c-2c-4 hoàn thành, 4c SpeechEnd hoàn thành, 4c-3 Pre-roll hoàn thành, 4d tích hợp đạt), không cần commit plan cho từng lỗi in log.

### 0.1. CỔNG NGHIỆM THU — ĐẠT / GHI NỢ / CHƯA ĐẠT
- ĐẠT: chức năng cốt lõi đúng mục tiêu, bằng chứng đại diện đủ, người học giải thích được luồng xử lý, không còn lỗi nghiêm trọng biết trước. Chuyển bước.
- ĐẠT CÓ ĐIỀU KIỆN: chức năng cốt lõi đạt; điểm hạn chế KHÔNG làm sai dữ liệu/kiến trúc và không chặn phụ thuộc bước kế tiếp. Ghi nợ kèm điều kiện tái hiện, hậu quả, khi nào phải quay lại. Chuyển bước.
- CHƯA ĐẠT: có nguy cơ hỏng bộ nhớ, mất/sai PCM, vi phạm thứ tự giao thức, race condition, deadlock, không phục hồi khi lỗi, hoặc bước sau phụ thuộc trực tiếp. Phải xử lý trước.
- Giới hạn thử nghiệm theo RỦI RO chứ không theo ngày: một đường bình thường, trường hợp biên quan trọng và một kịch bản lỗi liên quan (khi thích hợp). Không tự mở nhánh tối ưu mới nếu chưa có bằng chứng cần nó.
- Mọi tối ưu ngoài phạm vi như high-pass phức tạp, ADPCM, tinh chỉnh vi mô, nhiều loại tiếng ồn được ghi nợ/backlog, không làm ngay trừ khi cản trở chức năng tối thiểu.

### 0.2. CẬP NHẬT KẾ HOẠCH THEO MỐC
Mỗi lần cập nhật ghi:
1) Ngày, mốc vừa nghiệm thu và liên kết commit/log liên quan (nếu có).
2) Điều kiện đã thử; dự đoán so với thực tế; giới hạn của kết luận.
3) Trạng thái các mốc kế tiếp và nợ kỹ thuật phát sinh.
4) % hoàn thành theo cùng thước đo ở mục 8; không tự sửa % theo cảm giác.
Không thay đổi lộ trình cũ trong im lặng; việc đổi phạm vi phải có lý do.

## 1. MỤC TIÊU SẢN PHẨM
Nhấn nút một lần → ESP32 vào chế độ nghe → VAD phát hiện bắt đầu nói → gửi pre-roll và PCM 16 kHz / 16-bit / mono qua WebSocket → tự xác định hết câu → server STT tiếng Việt (Groq Whisper) → LLM (Groq) → TTS (edge-tts) hoặc lệnh/nhạc → stream PCM về ESP32 phát loa → quay lại nghe; nếu không nói trong 4 giây thì về chờ.
Tiêu chuẩn MVP: có một vòng hội thoại thật, ổn định trong điều kiện đặt micro hợp lý, có timeout và lỗi rõ ràng. Không bắt buộc chống được quạt thổi trực tiếp vào lỗ micro.

## 2. PHẦN CỨNG VÀ MÔI TRƯỜNG (GIỮ TỪ KẾ HOẠCH GỐC)
- ESP32-S3 N16R8; PSRAM octal 8 MB đã kiểm tra; PlatformIO espressif32@7.0.1 / Arduino core 2.0.17 / C++11; legacy I2S driver/i2s.h.
- Mic INMP441 trái (L/R nối GND) I2S_NUM_1 RX: SCK GPIO5, WS GPIO4, SD GPIO6. Chân phải từng đọc toàn 0; đã xác nhận chọn trái.
- OLED SSD1306 128×64: SDA GPIO41 / SCL GPIO42, U8g2 HW_I2C. Nút GPIO2 INPUT_PULLUP. Biến trở 100 kΩ GPIO1 ADC; LED RGB GPIO48.
- Loa 3Ω/8W + MAX98357A I2S_NUM_0 TX: BCLK GPIO15, LRCK GPIO16, DOUT GPIO7 (theo sơ đồ dự kiến, kiểm tra khi chặng 5).
- Firmware: https://github.com/9999lpt-source/CHATBOT_MINNY_ESP32S3
- Server: https://github.com/9999lpt-source/CHATBOT_MINNY
- Server Python 3.12 / FastAPI / uvicorn; local: `uvicorn app.main:app --host 0.0.0.0 --port 8000`; sau đó Render/TLS. Git phải bỏ qua .env, API keys, recordings/, .venv.
- Lib đã ghim trong kế hoạch gốc: ArduinoJson 7.4.3, WebSockets 2.7.3, U8g2 2.36.18; kiểm tra platformio.ini thực tế khi nâng cấp.

## 3. KIẾN TRÚC VÀ QUY TRÌNH BẮT BUỘC
- Module sở hữu trạng thái riêng và có API .h/.cpp; main.cpp điều phối qua callback/cờ/queue; module không tự gọi chéo tùy tiện.
- Một task duy nhất đụng OLED/I2C; một Network_Task duy nhất sở hữu WebSocket; Mic_Task duy nhất sở hữu callback PCM và VAD. Button_Task chỉ phát tín hiệu, không đụng VAD trực tiếp.
- Callback Mic_Task phải ngắn: không Serial dài, không cấp phát động, không chờ mạng/mutex lâu, không sleep; sai khung PCM phải được báo lỗi, không âm thầm bỏ mẫu giữa câu.
- PCM mono 16 kHz, signed 16-bit, khung 320 mẫu / 20 ms / 640 byte; mục tiêu 50 khung/giây. MIC_SHIFT=15 là giá trị tạm, chốt khi nghe WAV thật.
- Queue cấu trúc cố định, xQueueSend(..., 0) ở luồng ưu tiên cao; số bản ghi rơi phải đo được. Quan hệ liên task cần đúng ownership, thứ tự và timeout. volatile không thay thế đồng bộ hóa cho mọi kiểu truy cập; std::atomic/queue cho trường hợp cần thiết.
- StreamBuffer 160 KB ở PSRAM; Network_Task phát audio nhị phân. Network_Task chỉ gửi trong lượt hợp lệ và phải gửi audio_end sau khi hoàn tất dữ liệu của lượt; Mic_Task không gọi WebSocket trực tiếp.
- Khung audio là dữ liệu nhị phân không gắn turn; điều khiển JSON có turn; server Session lọc turn và giữ thứ tự. Lượt mới hủy lượt cũ đúng quy tắc, không để audio rơi vào lượt khác.
- initXxx() không chặn; tác vụ lâu trong task riêng; trạng thái chờ bên ngoài phải có timeout; ưu tiên mic > network > OLED.
- Lỗi phải nhìn thấy được. Stack task phải đo lại sau thay đổi lớn; giữ dư an toàn. USB CDC delay đầu setup để tránh mất log; timestamp trình Serial có thể trì hoãn vài giây, khi đo dùng millis().

## 4. GIAO THỨC ESP32 ↔ SERVER
- Endpoint: `/ws/minny`.
- ESP32 → server: `{"type":"audio_start","turn":N}`, PCM nhị phân liên tục, `{"type":"audio_end","turn":N}`, hoặc `{"type":"cancel"}` (turn tùy chọn).
- Server → ESP32: state (transcribing, thinking), command (LED), tts_start, tts_end, error (code, message, recoverable); music_title sau này.
- Server theo Session, turn tăng, loại bỏ lượt cũ, hủy/close sạch; không gộp audio giữa các lượt. Firmware lọc phản hồi turn cũ.
- Mức tham chiếu trong bản gốc: MAX_AUDIO_BYTES=640000 (~20 s), firmware max lời nói 15 s; NO_FRAME_TIMEOUT_S=6; TURN_TIMEOUT_S=25; StreamBuffer 160 KB ~5,12 s tại 32 KB/s. Khi triển khai xác nhận lại giá trị hiện hành ở hai đầu.

## 5. TIẾN ĐỘ THỰC TẾ

### Chặng 1 — Nền server [x]
Config, protocol, FastAPI main, thử endpoint: hoàn thành theo bản bàn giao gốc.

### Chặng 2 — Session [x]
Turn, sender queue, hủy lượt, close; fake_esp32 kịch bản 1-3: hoàn thành theo bản bàn giao gốc.
Nợ: bài test _clear_outbox() nhạy hơn, xem lại khi chặng 5.

### Chặng 3 — WebSocket firmware [x]
3a kết nối; 3b queue control + nút; 3c nhận tin + OLED + lọc turn; 3d heartbeat. Đã thực hiện theo bản bàn giao gốc; kiểm tra lại TLS/proxy khi chặng 7.

### Chặng 4 — Micro, VAD, ghi âm [~]
[x] 4a: INMP441 kênh trái, khung PCM, RMS/peak, MIC_SHIFT tạm.
[x] 4b-1: server nhận nhị phân, watchdog, ghi WAV; normal/stall/long đã thử.
[x] 4b-2a: callback Mic_Task 320 mẫu / 20 ms, đo ~50 khung/giây; không blocking.
[x] 4b-2b: firmware đã có wsPushAudio/StreamBuffer + Network_Task gửi audio (thể hiện ở code đang dùng và các phiên thử trước). Giữ tiêu chí đo trường hợp mạng khựng.
[x] 4b-2c: nhấn nút gửi audio_start → 5 giây PCM → audio_end; chức năng trên đường legacy đã qua thử theo tiến độ hội thoại.
[~] 4b-3: NGHE WAV giọng thật và chốt MIC_SHIFT cuối; chưa có bằng chứng nghiệm thu đầy đủ trong bản rà soát này, cần đối chiếu log/file khi có dịp. Không đánh dấu xong nếu chưa kiểm chứng.

4c — VAD và Pre-roll (không được lẫn trạng thái kết thúc VAD với chatbot state machine ở 6e):
[x] 4c-2a: RMS 64-bit sum-of-squares / sqrtf cho khung 320 mẫu.
[x] 4c-2c-1: hiệu chuẩn 25 khung / 500 ms, lấy median nền; Calibrated phát một lần.
[x] 4c-2c-2: ngưỡng start=max(3N, N+400), keep=max(2N,N+150), keep<start, clamp 32768; test biên đã qua.
[x] 4c-2c-3: Listening → Candidate xác nhận 5 khung >= startThreshold / 100 ms → Speaking, SpeechStart phát đúng một lần; test PCM và INMP441. Có hạn chế gió trực tiếp.
[x] 4c-2c-4a: Thu thập 25 RMS nền hợp lệ trong Listening, tính median backgroundNoise, phát HasNewBackground=8. Đã qua 7 kịch bản PCM và 9 phiên INMP441. Nghiệm thu: 2026-12-09.
[x] 4c-2c-4b: Cập nhật noiseFloor thích nghi từ median 25 mẫu nền hợp lệ, làm mượt 1/8, giới hạn thay đổi ±32 và tính lại hai ngưỡng. Nghiệm thu có điều kiện ngày 2026-12-09.
[ ] 4c-2c-4c: kiểm thử thích nghi nền trong vận hành mục tiêu; không đòi chống gió cực mạnh.
[x] 4c-2d-1: Speaking/SpeechEnd (60 khung im lặng tích lũy / 1200 ms, xác nhận nói tiếp 5 khung keepThreshold). Đạt có điều kiện.
[x] 4c-2d-2: Minimum Speech (tối thiểu 10 khung xác nhận / 200 ms). PCM 5/5 đạt; nói bình thường 4/4 đạt; đã quan sát 3 Rejected trên micro thật.
[x] 4c-2d-3: MaxDuration (tối đa 750 khung / 15 giây, ưu tiên SpeechEnd). PCM 4/4 đạt; micro thật 3 phiên đúng 750 khung.
[x] 4c-2d-4: NoSpeech (timeout 200 khung / 4 giây sau hiệu chuẩn). PCM 5/5 đạt; micro thật 6 phiên NoSpeech đúng mốc, 5 phiên Speaking không bị timeout.
Nghiệm thu cụm 4c-2d: 2026-12-13. Trạng thái: Đạt có điều kiện.

[x] 4c-3 — Pre-roll 300 ms (ring buffer 15 khung × 320 mẫu int16_t = 9.600 B tĩnh):
- 4c-3a (Ghi PCM): Đạt. Dùng `memcpy`, quay vòng `writeIndex = (writeIndex + 1) % FRAME_COUNT`, giữ `validFrames <= 15`, chặn `nullptr` và sai kích thước khung.
- 4c-3b (Đọc PCM): Đạt. `preRollGetFrame(logicalIndex)` trả về con trỏ hằng theo thứ tự từ cũ nhất (`0`) đến mới nhất (`validFrames - 1`); ngoài phạm vi trả về `nullptr`.
- 4c-3c (Kiểm thử Ring Buffer độc lập): Đạt 6/6 case (0, 8, 15, 18, 32 khung nối tiếp, reset ghi F100..F102 và chặn ghi lỗi).
- 4c-3d-1 (Ghép với VAD trong `processVadDiagFrame()`): Đạt review code. Lấy trạng thái VAD trước xử lý, chỉ push khi `Listening` hoặc `Candidate` và gọi `preRollPushFrame()` trước `vadProcessFrame()`; dùng `std::atomic<uint32_t>` đếm lỗi ghi; reset khi phiên mới, `Rejected`, `NoSpeech`.
- 4c-3d-2 (Kiểm thử phối hợp VAD + Pre-roll trên micro thật): Đạt.
  - Case A (Không nói): Calibrated `pre=0`, Listening đầy `pre=15`, NoSpeech (frame 225) reset `pre=0`.
  - Case B (Nói bình thường): SpeechStart tại frame 65, SpeechEnd tại frame 312, pre-roll giữ 15 khung trong suốt Speaking.
  - Case C (Phiên mới & Rejected): reset thành công giữa request 3 và 4; `Rejected` hoạt động đúng tại request 4.
- Nghiệm thu cụm 4c-3: 2026-12-17. Trạng thái: Đạt có điều kiện (tích hợp toàn cụm 4c hoàn thành, chuẩn bị sang 4d).

[ ] 4d — Ghép VAD, Pre-roll với stream WebSocket: nút chỉ bật nghe; khi SpeechStart mới gửi audio_start và mở turn; phát pre-roll (0..validFrames-1, không gửi lặp khung SpeechStart) + PCM Speaking; SpeechEnd mới audio_end; mạng lỗi/hết thời gian/Rejected hủy lượt; server nhận WAV nguyên câu, không mất âm đầu hoặc dư đuôi quá mức; đảm bảo Network_Task/StreamBuffer giữ thứ tự.

### Chặng 5 — Loa và PCM về [ ]
MAX98357A/I2S_NUM_0 TX; ring buffer PSRAM ~256 KB; pre-buffer ~300 ms; volume biến trở; server stream PCM có điều tốc; nghe WAV thử. Kiểm tra bỏ đói task, underrun, reconnect. Viết lại test _clear_outbox() nhạy hơn. Quyết định WiFi.setSleep(false) bằng đo thực tế.

### Chặng 6 — AI và hội thoại [ ]
6a STT Groq Whisper tiếng Việt, đóng WAV trong bộ nhớ, thay fake pipeline; kiểm tra tài liệu hiện hành trước code.
6b Groq LLM + parser lệnh; lịch sử trong Session.
6c TTS edge-tts MP3 → PCM 16 kHz bằng thư viện phù hợp; kiểm tra tính khả thi/đường phát.
6d LED commands và controlLed (giữ giao thức nhất quán).
6e chatbot state machine IDLE/LISTENING/PROCESSING/SPEAKING/ERROR; một nơi duy nhất quyết định OLED/state; tự quay lại nghe; phục hồi lỗi.
6f music.py + music_title; có thể hoãn nếu MVP hội thoại cần được ưu tiên, nhưng giữ trong lộ trình.

### Chặng 7 — Triển khai và nghiệm thu toàn hệ [ ]
Ghim requirements; dựng môi trường sạch; Render, TLS 443/SSL và timeout cold-start; biến môi trường chứa secrets; tắt SAVE_WAV và tránh lưu dữ liệu giọng nói không cần; kiểm tra heartbeat qua proxy, stack qua TLS, mất mạng, lượt dồn, hồi phục. Docker/ADPCM chỉ khi có lý do kỹ thuật.

## 6. MỐC GẦN NHẤT VÀ ĐIỀU KIỆN CHUYỂN BƯỚC
**Đã hoàn thành: 4c — VAD và Pre-roll 300 ms (đạt có điều kiện ngày 2026-12-17).**
**Đang chuyển sang: 4d — Tích hợp VAD, Pre-roll và WebSocket.**

Mục tiêu tiếp theo (4d):
- Mở `audio_start` và turn trên WebSocket khi có `SpeechStart`.
- Xả `preRollGetFrame(0 .. validFrames - 1)` đúng thứ tự từ cũ đến mới rồi `preRollReset()`, không gửi lặp khung kích hoạt `SpeechStart`.
- Gửi trực tiếp PCM trong `Speaking`, gửi `audio_end` khi `SpeechEnd`/`MaxDuration`.
- Xử lý sạch `Rejected`, `NoSpeech`, mất mạng, lỗi push StreamBuffer.
- Xác minh file WAV thu được trên server và chốt `MIC_SHIFT` (4b-3).

## 7. NỢ KỸ THUẬT / BACKLOG CÓ ĐIỂM QUAY LẠI
[Ưu tiên trước/trong 4d]
- Pre-roll 300 ms hiện bao gồm 100 ms xác nhận `Candidate` (200 ms lịch sử trước chuỗi Candidate + 100 ms xác nhận `SpeechStart`). Chưa tăng dung lượng nếu chưa có bằng chứng mất âm đầu.
- Chưa kiểm chứng toàn bộ chuỗi mẫu PCM thực tế qua đường truyền WebSocket; cần bảo đảm không gửi mất hoặc lặp khung `SpeechStart` khi tích hợp 4d.
- Xác minh 4b-3 bằng nghe file WAV và chốt `MIC_SHIFT`.
- `Rejected` phải hủy lượt thu phía server, không đưa lượt bị loại sang STT.

[Ưu tiên khi hoàn thiện VAD] Việc thu 25 mẫu nền hợp lệ có thể kéo dài nếu Candidate xuất hiện liên tục; mẫu cũ có thể không còn đại diện.

[Ưu tiên điều kiện lắp đặt] Gió quạt thổi TRỰC TIẾP vào INMP441 có thể làm noiseFloor lên 4708–9510 và miss SpeechStart; cũng có lần gây SpeechStart giả. Vị trí lắp đặt tránh gió trực tiếp là yêu cầu thực tế cho MVP.

[Chặng 5] _clear_outbox() test nhạy hơn trong điều kiện có audio PCM trong queue; kiểm tra độ trễ/underrun loa.

[Chặng 6e] Timeout phản hồi đầu tiên và sau audio_end; trạng thái OLED/WS chỉ do state machine quản lý, tránh chữ lỗi cũ và các task ghi đè; chuyển turnCounter vào chatbot; tự nghe tiếp.

[Chặng 7] TLS/Render heartbeat, cold start, stream PCM, stack, IP laptop không tĩnh/DHCP reservation, lastUserAction portal, giảm CORE_DEBUG_LEVEL; cân nhắc kiểm tra số khung mic thực nhận so với mục tiêu 50 fps.

[Tùy chọn sau MVP / Nâng cao]
- **Lọc hai tầng (Two-stage VAD):** Thêm lớp AI kiểm tra giọng nói con người trên server Python trước bước STT để chặn nhiễu/búng tay lọt lưới từ VAD RMS trên ESP32; nếu không có giọng người thì trả mã lỗi nhẹ về ESP32 đóng lượt.
- ADPCM, Docker, bộ lọc ồn nâng cao, tối ưu RMS/queue nhỏ chưa gây vấn đề.

[Khi nghiệm thu VAD/4d] Giữ nguyên các nợ kỹ thuật VAD đã ghi nhận: khả năng bỏ sót giọng nói nhỏ khi nền hiệu chuẩn cao; bài im lặng/búng tay từng có 1/4 phiên SpeechStart giả; nhiễu vượt keepThreshold có thể trì hoãn SpeechEnd.

## 8. CÁCH ĐO % TIẾN ĐỘ (NHẤT QUÁN, KHÔNG ĐỒNG NHẤT VỚI CÔNG SỨC)
Báo cáo hai cách:
A. **Tiến độ lộ trình theo CHẶNG**: 7 chặng có cùng trọng số 1/7 để dễ tái lập qua các kỳ. Chặng hoàn tất = 100%; chặng đang làm được ước lượng rõ từ các cụm chức năng và nêu lý do; chặng chưa làm = 0%.
B. **Trạng thái chất lượng**: nói rõ đã có bằng chứng gì và còn cổng nghiệm thu gì. Không giả vờ số % đo chính xác thời gian/độ khó.

Chốt cập nhật 2026-12-17:
- Chặng 1: 100%; Chặng 2: 100%; Chặng 3: 100%.
- Chặng 4: **80%** (4a đạt, 4b truyền PCM cơ bản đạt còn chờ nghe WAV 4b-3, toàn bộ cụm 4c VAD + Pre-roll đã hoàn thành nghiệm thu có điều kiện, còn 4d tích hợp WebSocket).
- Chặng 5: 0%; Chặng 6: 0%; Chặng 7: 0%.
- Tổng: (100 + 100 + 100 + 80 + 0 + 0 + 0) / 7 = **54,3%**.
- Đây là CHỈ SỐ TIẾN ĐỘ THEO CHẶNG, KHÔNG PHẢI % thời gian hoặc độ khó đã hoàn thành.

## 9. BÀI HỌC VÀ GIỚI HẠN ĐÃ XÁC NHẬN
- Test chạy đúng chưa chắc thử đúng điều cần bảo vệ. Dự đoán trước, đối chiếu với hiện tượng và giới hạn kết luận.
- Không chặn Mic_Task: callback delay(100 ms) từng khiến tốc độ khung giảm mạnh mà số khung ngắn không báo lỗi; đo throughput riêng.
- Watchdog/timeout server phải tương thích với khả năng chịu nghẽn firmware; không gửi audio vào lượt đã chết.
- Phân lớp debug: raw mic → PCM/WebSocket/WAV → VAD → ghép stream → loa → AI; không điều tra tất cả tầng cùng lúc.
- RMS chỉ đo năng lượng, không chứng minh đó là tiếng nói; 5 khung Candidate lọc xung nhiễu ngắn nhưng không phân biệt hoàn toàn gió/giọng.
- `noiseFloor` và ngưỡng phải xuất phát cùng miền tín hiệu với RMS dùng so sánh (nếu có high-pass cho VAD thì hiệu chuẩn cũng phải dùng tín hiệu được lọc).
- Với pre-roll ring buffer, trạng thái trước khi gọi `vadProcessFrame()` mới quyết định khung hiện tại có được đẩy vào bộ đệm hay không, để không bỏ sót khung kích hoạt `SpeechStart`.
- **C++ signed/unsigned trong phép chia:** Biến `delta` kiểu `int32_t` âm có thể bị chuyển sang số không dấu khi chia cho hằng `uint32_t`, khiến kết quả sai dù phép trừ trước đó đúng. Sửa `NOISE_SMOOTH_DIVISOR` và `NOISE_MAX_STEP` thành `int32_t`.

## 10. BÀN GIAO KHI MỞ CHAT MỚI
1. Đọc chính plan.md này và bản code mới nhất trên GitHub (đặc biệt main.cpp, preRoll.cpp/h, vad.cpp/h, config.h, micCapture, wsClient; server session/main/protocol/config khi bước liên quan). Không dựa vào tên API từ trí nhớ.
2. Tóm tắt mục tiêu hiện tại, những gì đã có bằng chứng, phần chưa xác minh và một nhiệm vụ nhỏ nhất để tiếp tục; giữ phong cách mentor, người dùng tự viết code.
3. Đang ở bước chuẩn bị **4d — Tích hợp VAD, Pre-roll và WebSocket**.
4. Khi hoàn thành tiểu mốc lớn, cập nhật plan.md trên cả hai repo, ghi ngày/commit/log/tiêu chí nghiệm thu/nợ kỹ thuật và % theo mục 8.
5. Không đặt lại deadline 20/12 trừ khi người dùng chủ động yêu cầu trong tương lai.