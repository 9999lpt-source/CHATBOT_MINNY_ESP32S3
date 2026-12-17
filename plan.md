# CHAT_BOT MINNY — KẾ HOẠCH, BÀN GIAO VÀ TIÊU CHÍ NGHIỆM THU

Cập nhật: 2026-12-17  
Trạng thái: 4a, 4b đạt; 4c đạt có điều kiện.  
Tiếp theo: 4d-1 — thiết kế vòng đời lượt thu và đồng bộ Mic_Task / Network_Task.

> Hiểu đủ sâu để làm đúng. Kiểm thử đủ chắc để tin tưởng. Hoàn thành đủ tốt để đi tiếp.

## 0. Triết lý và quy trình học
- Dự án học tập tạo sản phẩm thật; hiểu kiến trúc, dữ liệu, thuật toán và quyết định kỹ thuật. Không deadline cố định; mốc 20/12 đã bỏ.
- Giữ lộ trình 7 chặng; chỉ đổi thứ tự vì phụ thuộc kỹ thuật, ghi lý do. Người học tự viết code lõi; mentor giải thích, chia bước nhỏ, review đúng code đã push; helper test/HTML portal có thể sao chép.
- Mục tiêu → giải thích → dự đoán → tự viết → test chọn lọc → review → nghiệm thu → ghi nợ. Không lặp test không tạo bằng chứng mới; không dùng timestamp Serial Monitor làm thước đo trễ tuyệt đối.
- `plan.md` ở repo firmware là nguồn kế hoạch chuẩn; cập nhật sau mốc đủ lớn, không duy trì song song plan.txt. Nếu cần bản tham chiếu ở repo server, trỏ về nguồn chuẩn.

### 0.1. Cổng nghiệm thu
- Đạt: chức năng cốt lõi đúng, bằng chứng đại diện đủ, hiểu luồng xử lý; chuyển bước.
- Đạt có điều kiện: hạn chế không chặn phụ thuộc, ghi điều kiện tái hiện, hậu quả và điểm quay lại; chuyển bước.
- Chưa đạt: mất/sai dữ liệu, race, deadlock, sai giao thức, không phục hồi hoặc chặn bước sau; sửa trước.
- Test theo rủi ro: đường bình thường, biên quan trọng, lỗi liên quan. Không tối ưu khi chưa có bằng chứng cần thiết.

### 0.2. Cập nhật theo mốc
Ghi ngày, commit/log nếu có, dự đoán và thực tế, giới hạn, nợ kỹ thuật, bước tiếp theo và % theo mục 8. Không tự đổi phạm vi trong im lặng.

## 1. Mục tiêu sản phẩm
Nhấn nút một lần → nghe → VAD phát hiện lời nói → gửi pre-roll và PCM 16 kHz/16-bit/mono qua WebSocket → tự kết thúc câu → Groq Whisper tiếng Việt → Groq LLM → edge-tts hoặc lệnh/nhạc → PCM về loa → tự nghe tiếp; không nói 4 giây thì về chờ. MVP ổn định ở vị trí micro hợp lý, có timeout và lỗi rõ ràng; không bắt buộc chống gió trực tiếp.

## 2. Phần cứng và môi trường
- ESP32-S3 N16R8, PSRAM octal 8 MB đã kiểm tra; PlatformIO espressif32@7.0.1, Arduino core 2.0.17, C++11, legacy I2S.
- INMP441 kênh trái L/R GND, I2S_NUM_1 RX: SCK5, WS4, SD6. OLED SSD1306 128×64 SDA41/SCL42 U8g2 HW_I2C; nút GPIO2 INPUT_PULLUP.
- Dự kiến chặng 5: MAX98357A + loa 3Ω/8W, I2S_NUM_0 TX BCLK15/LRCK16/DOUT7, biến trở 100 kΩ GPIO1 ADC; LED RGB48. Xác minh khi triển khai.
- Firmware: https://github.com/9999lpt-source/CHATBOT_MINNY_ESP32S3
- Server: https://github.com/9999lpt-source/CHATBOT_MINNY
- Python 3.12, FastAPI, uvicorn; local `uvicorn app.main:app --host 0.0.0.0 --port 8000`; Render/TLS sau. Bỏ qua .env, API keys, recordings/, .venv trong Git.
- Lib tham chiếu: ArduinoJson 7.4.3, WebSockets 2.7.3, U8g2 2.36.18; đối chiếu platformio.ini khi nâng cấp.

## 3. Kiến trúc và quy tắc bắt buộc
- Module sở hữu trạng thái riêng, API .h/.cpp; main.cpp điều phối. OLED_Task sở hữu I2C; Network_Task sở hữu WebSocket; Mic_Task sở hữu PCM, VAD và pre-roll; Button_Task chỉ phát tín hiệu.
- Callback mic không Serial dài, cấp phát động, sleep, chờ mạng/mutex lâu. Sai khung hoặc mất PCM giữa câu phải báo lỗi/hủy lượt, không âm thầm bỏ qua.
- PCM signed int16 mono 16000 Hz, 320 mẫu/20 ms/640 byte, 50 fps. MIC_SHIFT=15 chốt cho MVP ngày 17/12; giữ miền RMS nhất quán.
- Queue cấu trúc cố định, xQueueSend timeout 0 ở luồng ưu tiên cao; đo report rơi. volatile không thay thế đồng bộ; atomic/queue theo ownership.
- StreamBuffer 160 KiB (163840 byte, 5,12 s), PSRAM; Network_Task gửi nhị phân đúng lượt, audio_end sau khi drain dữ liệu. Mic_Task không gọi WebSocket trực tiếp.
- PCM nhị phân không có turn; tuyệt đối không trộn lượt. Lượt mới hủy lượt cũ đúng giao thức.
- initXxx không chặn; tác vụ lâu có task riêng; timeout hữu hạn; ưu tiên mic > network > OLED. Đo stack sau thay đổi lớn, giữ dư an toàn. USB CDC delay đầu setup; đo bằng millis() thay vì timestamp monitor.

## 4. Giao thức ESP32 ↔ server
- Endpoint `/ws/minny`.
- ESP → server: `{"type":"audio_start","turn":N}`, PCM nhị phân, `{"type":"audio_end","turn":N}`, hoặc `{"type":"cancel"}` (turn tùy chọn).
- Server → ESP: state (transcribing/thinking), command LED, tts_start/end, error (code/message/recoverable), music_title sau này.
- Session quản lý turn tăng, hủy/close sạch, lọc lượt cũ; firmware lọc phản hồi cũ.
- Tham chiếu: MAX_AUDIO_BYTES=640000 (20 s), NO_FRAME_TIMEOUT_S=6, TURN_TIMEOUT_S=25; xác minh code hai đầu trước 4d. Max VAD 750 khung gồm 5 Candidate; tổng PCM có thể tới 760 khung/15,2 s nếu pre-roll đầy (không gửi lặp 5 khung Candidate).

## 5. Lộ trình và tiến độ thực tế

### Chặng 1 — Nền server [x]
Config, protocol, FastAPI main, endpoint: đạt theo bàn giao gốc.

### Chặng 2 — Session [x]
Turn, sender queue, cancel/close, fake_esp32 kịch bản 1–3: đạt theo bàn giao gốc. Nợ test _clear_outbox() ở chặng 5.

### Chặng 3 — WebSocket firmware [x]
3a kết nối; 3b queue control/nút; 3c nhận tin/OLED/lọc turn; 3d heartbeat. TLS/proxy kiểm tra ở chặng 7.

### Chặng 4 — Micro, VAD, ghi âm [~]
- [x] 4a: INMP441 trái, PCM, RMS/peak.
- [x] 4b-1: server binary/watchdog/WAV, normal/stall/long.
- [x] 4b-2a: callback 320 mẫu/20 ms, ~50 fps, không blocking.
- [x] 4b-2b: wsPushAudio/StreamBuffer, Network_Task gửi PCM; kiểm tra nghẽn lại ở 4d.
- [x] 4b-2c: legacy audio_start → PCM 5 s → audio_end.
- [x] 4b-3: nghiệm thu WAV và chốt MIC_SHIFT=15 cho MVP (17/12/2026).
  - Ba lượt 250 khung, elapsed 4980/4980/4979 ms, ok=1, pushError=0; server nhận 160000 byte/lượt, WAV 160044 byte.
  - File turn1_155540.wav, turn2_155547.wav, turn3_155552.wav: header PCM mono 16 kHz, 16-bit, 80000 mẫu, 5 s; peak 4976/5160/5459; RMS toàn file 681/695/739; không clipping, không khung toàn 0.
  - Người học nghe: hơi nhỏ ở 50% âm lượng laptop nhưng rõ, không rè/đứt quãng, tốc độ tự nhiên. Mentor kiểm tra số liệu, chưa nghe độc lập. Turn 2 bị hủy sau ghi WAV khi chuyển lượt; không thiếu byte.
  - Không tăng gain ngay vì VAD đã kiểm thử ở shift 15; đánh giá lại khi STT có bằng chứng cần thiết.

#### 4c — VAD và Pre-roll [x, có điều kiện]
- [x] 4c-2a: RMS sum-of-squares 64-bit / sqrtf, 320 mẫu.
- [x] 4c-2c-1: median 25 khung/500 ms hiệu chuẩn, Calibrated một lần.
- [x] 4c-2c-2: start=max(3N,N+400), keep=max(2N,N+150), keep<start, clamp 32768; test biên đạt.
- [x] 4c-2c-3: Listening → Candidate → Speaking sau 5 khung liên tiếp >= startThreshold; SpeechStart một lần; PCM và mic đạt, hạn chế gió trực tiếp.
- [x] 4c-2c-4a: thu 25 RMS nền hợp lệ trong Listening, median, HasNewBackground=8; 7 bài PCM và 9 phiên mic (3 yên tĩnh, 3 quạt ngoài luồng gió, 3 nói nhỏ); chưa đổi ngưỡng. Nghiệm thu 09/12.
- [x] 4c-2c-4b: thích nghi nền median, làm mượt 1/8, clamp ±32; 4 bài PCM đạt; mic đạt có điều kiện 09/12, còn hạn chế giọng nhỏ/nền cao.
- [~] 4c-2c-4c: đã thử các môi trường ổn định; chưa có đối chứng thay đổi nền trong cùng phiên. Chuyển kiểm chứng sang 4d nếu ảnh hưởng MVP, không coi đã test đầy đủ.
- [x] 4c-2d-1: 60 khung thấp/1200 ms tích lũy kể từ lần xác nhận nói tiếp; 5 khung >=keep liên tiếp reset silence; chuỗi chưa xác nhận giữ nguyên silence. PCM đạt, mic A/B/C 10/10; nhiễu có thể trì hoãn/kết thúc sai.
- [x] 4c-2d-2: min 10 voiced frames/200 ms gồm 5 Candidate; không cộng chuỗi keep chưa xác nhận. PCM 5/5, nói bình thường 4/4, quan sát 3 Rejected thật.
- [x] 4c-2d-3: max 750 speech frames/15 s gồm im lặng; SpeechEnd ưu tiên nếu đồng thời đủ điều kiện; kiểm tra voicedFrames. PCM 4/4 case khả thi; Rejected tại 750 bất khả thi với cấu hình hiện tại nhưng giữ phòng vệ; 3 phiên mic MaxDuration đúng 750.
- [x] 4c-2d-4: NoSpeech 200 processedFrames/4 s sau hiệu chuẩn, Listening/Candidate; không timeout Speaking. Tại biên, cần bảo toàn SpeechStart nếu đã xác nhận (đối chiếu vad.cpp trước 4d; bản plan cũ ghi ưu tiên NoSpeech, chưa xác minh lại code ở lần cập nhật này). Theo bàn giao 13/12: PCM 5/5, 6 NoSpeech đúng mốc, 5 Speaking không timeout, 2 nhận nhầm nhiễu.
- [x] 4c-3a/b: preRoll.cpp ring tĩnh 15×320 int16 = 9600 byte; reset metadata, deep copy, đọc logical oldest→newest, nullptr ngoài phạm vi. Pointer mượn chỉ dùng ngay, không giữ qua ghi/reset.
- [x] 4c-3c: 6/6 case; 0, 8, 15, 18, 32 khung và reset F100–102; sau 18 đọc F4–18, sau 32 đọc F18–32; invalid null/short không đổi valid. Helper kiểm tra mẫu đầu/cuối, chưa kiểm toàn bộ 320 mẫu.
- [x] 4c-3d: Mic_Task reset khi request mới/NoSpeech; ghi PCM trước vadProcessFrame nếu trạng thái trước là Listening/Candidate; không reset khi Candidate thất bại; không ghi Calibrating/Idle/Speaking. SpeechStart nằm trong pre-roll. 300 ms đầy gồm 200 ms lịch sử + 100 ms Candidate, không phải 300 ms trước onset thực.
  - Review main.cpp: atomic lỗi push, queue report preRollFrames, log ở loop; không blocking mới.
  - 17/12: A r1 Calibrated F25 pre0, F50 pre15, NoSpeech F225 pre0, Idle đến F1000. B r2 Start F65, End F312, pre15 giữ đến F1000. C r3 Start F89, End F348, pre15; r4 Calibrated pre0, Start F57, Rejected F132 voiced5, pre15. 3/3 nhóm đạt mục tiêu pre-roll; r4 có thể là false start nếu không nói.
  - Log pre chỉ đo số khung, không chứng minh nội dung bất biến hay thứ tự truyền; kiểm chứng PCM end-to-end ở 4d. Chưa test thực thi trường hợp SpeechStart khi pre chưa đầy; logic đã review.
- Nghiệm thu toàn cụm 4c ngày 17/12: đạt có điều kiện, không mở thêm test VAD độc lập nếu chưa có bằng chứng ảnh hưởng. Tốc độ/stack sau tích hợp cần đo lại.

#### 4d — Ghép VAD, Pre-roll và WebSocket [ ]
- [ ] 4d-1: đọc code hiện hành main.cpp, wsClient.h/.cpp, protocol, config, vad và server Session; thiết kế vòng đời lượt thu, ownership, đồng bộ, timeout, cơ chế giữ PCM khi chờ mở lượt. Chưa chọn giải pháp triển khai.
- [ ] 4d-2: nút chỉ yêu cầu nghe; guard/hiệu chuẩn; SpeechStart mới cấp turn và yêu cầu audio_start; NoSpeech không mở lượt.
- [ ] 4d-3: pre-roll oldest→newest rồi PCM trực tiếp từ khung sau SpeechStart; giữ cả PCM đến trong thời gian chờ Network_Task; không giữ pointer mượn, không block mic; không mất/lặp/trộn turn.
- [ ] 4d-4: SpeechEnd/MaxDuration gửi audio_end sau khi đẩy khung cuối và drain; Rejected cancel/discard, không STT; NoSpeech kết thúc nghe không gửi audio. Reset đúng vòng đời.
- [ ] 4d-5: mất mạng, queue/buffer đầy, timeout, nhấn thay lượt; hủy sạch, không gửi end thành công cho lượt hỏng; phục hồi phiên sau.
- [ ] 4d-6: end-to-end PCM đánh số để kiểm tra thứ tự/nội dung; mic thật nghe WAV nguyên câu, âm đầu/đuôi, byte count, thời lượng, 50 fps và stack; test lỗi đại diện. Chỉ nghiệm thu khi dữ liệu và giao thức đúng.

### Chặng 5 — Loa và PCM về [ ]
MAX98357A/I2S_NUM_0 TX; ring PSRAM ~256 KiB, pre-buffer ~300 ms, volume biến trở; server pacing PCM; nghe WAV thử, underrun/reconnect, task starvation. Test _clear_outbox() nhạy hơn; quyết định WiFi.setSleep(false) bằng đo thực tế.

### Chặng 6 — AI và hội thoại [ ]
- 6a Groq Whisper tiếng Việt, WAV trong bộ nhớ, thay fake pipeline; kiểm tra tài liệu hiện hành, đánh giá gain/STT.
- 6b Groq LLM, parser lệnh, lịch sử Session.
- 6c edge-tts MP3 → PCM 16 kHz bằng thư viện phù hợp; kiểm tra tính khả thi đường phát.
- 6d LED commands/controlLed, giao thức nhất quán.
- 6e chatbot state machine IDLE/LISTENING/PROCESSING/SPEAKING/ERROR; một nơi quyết định OLED/state, tự nghe tiếp, phục hồi lỗi.
- 6f music.py/music_title; có thể hoãn sau MVP hội thoại nhưng giữ lộ trình.

### Chặng 7 — Triển khai và nghiệm thu toàn hệ [ ]
Ghim requirements, môi trường sạch, Render/TLS443, cold-start timeout, secrets env, tắt SAVE_WAV, heartbeat proxy, stack TLS, mất mạng/lượt dồn/phục hồi. Docker/ADPCM chỉ khi có lý do.

## 6. Mốc hiện tại và điều kiện chuyển bước
Đang chuẩn bị 4d-1. 4b-3 và 4c đã nghiệm thu; không quay lại tối ưu gain/VAD nếu chưa có bằng chứng mới.

Nhiệm vụ nhỏ nhất: review API và luồng hiện tại của wsClient, main, Session; trả lời cách giữ PCM từ SpeechStart đến khi Network_Task mở lượt mà không block Mic_Task. Chưa viết code trước khi thống nhất ownership và thứ tự start → pre-roll → live PCM → end/cancel.

Cổng 4d: không mất/lặp/trộn PCM, không end trước drain, không STT lượt Rejected, lỗi hủy sạch, WAV nguyên câu. Với pre-roll đầy, số khung WAV dự kiến = preRollFrames + speechFrames - 5; công thức chỉ áp dụng lượt thành công gửi đủ khung, không cắt đuôi. Ví dụ Case B: 15+252-5=262 khung, 167680 byte, 5,24 s.

## 7. Nợ kỹ thuật và điểm quay lại
- 4d: thứ tự start/pre-roll/live/end, chờ mở lượt, lỗi buffer/mạng, cancel Rejected, đồng bộ turn; đây là cổng bắt buộc, không phải tối ưu tùy chọn.
- 4d: nền thay đổi cùng phiên chưa kiểm chứng; 25 mẫu nền có thể kéo dài khi Candidate liên tục, chỉ thêm expiration nếu có ảnh hưởng.
- Vị trí mic: gió trực tiếp từng làm noiseFloor 4708–9510, miss/false start. Đưa mic ngoài luồng gió cải thiện; không phải thử mút chắn gió. Nếu cần, bố trí lại/foam/high-pass VAD độc lập PCM STT, hiệu chuẩn cùng miền tín hiệu.
- 4d/6a: giọng nhỏ/nền cao; A/B fixed 3/3, adaptive 2/3, phiên thất bại startThreshold ban đầu 1305; chưa đủ quy lỗi thích nghi. RMS không phân biệt hoàn toàn tiếng nói/nhiễu. 13/12 im lặng 1/4 và búng tay 1/4 false start; voice 44 s có phiên end 10,6 s chưa rõ nghỉ thực hay miss. 17/12 r4 Start rồi Rejected; nhiễu keep có thể trì hoãn end. Chỉ chỉnh khi ảnh hưởng WAV/STT/MVP.
- 6a: WAV hơi nhỏ, giữ shift15; đánh giá nhận dạng trước tăng gain. Nếu đổi shift, kiểm tra lại VAD và clipping.
- 5: _clear_outbox() khi queue có PCM, độ trễ/underrun.
- 6e: timeout phản hồi đầu tiên/sau audio_end, OLED tránh ghi đè, turnCounter vào chatbot, tự nghe tiếp.
- 7: TLS/Render heartbeat/cold start, stack, IP DHCP reservation, lastUserAction portal, CORE_DEBUG_LEVEL, đo fps thực; xem lại save_wav đồng bộ ở 6a.
- Sau MVP tùy chọn: ADPCM, Docker, lọc ồn nâng cao, tối ưu RMS/queue nhỏ.

## 8. Cách đo tiến độ
Bảy chặng trọng số bằng nhau 1/7; % là chỉ số lộ trình, không phải thời gian/công sức. Chặng đang làm ước lượng theo cụm chức năng, chỉ cập nhật sau mốc lớn.

| Chặng | Tiến độ |
|---|---:|
| 1 | 100% |
| 2 | 100% |
| 3 | 100% |
| 4 | 80% |
| 5 | 0% |
| 6 | 0% |
| 7 | 0% |

Tổng (100+100+100+80)/7 = 54,3%. Mốc 17/12: 4a/4b/4c đã nghiệm thu, 4d chưa triển khai; 80% là ước lượng đã đề xuất, không đo khối lượng chính xác. Khi chặng 4 đạt: 57,1%. Chất lượng: 4c có điều kiện, 4d còn cổng dữ liệu/giao thức.

## 9. Bài học
- Test đúng mục tiêu, dự đoán trước, phân biệt bằng chứng và suy luận. Callback delay100 ms từng giảm fps dù không báo khung ngắn.
- Watchdog server tương thích nghẽn firmware; không gửi lượt đã chết. Debug theo tầng raw mic → PCM/WS/WAV → VAD → ghép stream → loa → AI.
- RMS đo năng lượng; hiệu chuẩn và ngưỡng cùng miền tín hiệu. Signed/unsigned: delta int32 âm chia uint32 từng khiến nền 200, đo120 tăng232 thay vì giảm190; sửa divisor/max step int32, test hai chiều.
- Ring buffer: logical khác physical; deep copy PCM vì mảng nguồn tái sử dụng; valid không chứng minh nội dung bất biến. Candidate thất bại không reset lịch sử; ghi trước VAD giữ khung SpeechStart; không gửi lại khung đó.
- Tăng gain số tăng cả nhiễu, không tự cải thiện SNR. Đủ bằng chứng thì chuyển bước, tránh tối ưu sớm.

## 10. Bàn giao khi mở chat mới
1. Đọc plan.md này và code mới nhất đúng repo/branch; không suy đoán API từ trí nhớ.
2. Tóm tắt mục tiêu, bằng chứng, giới hạn và nhiệm vụ nhỏ nhất; mentor hướng dẫn, người học tự viết.
3. Hiện tại 4d-1: thiết kế vòng đời lượt và đồng bộ Mic_Task/Network_Task; 4b-3 đã đạt, 4c đạt có điều kiện.
4. Cập nhật plan.md sau mốc lớn, ghi ngày/commit/log/nợ/%; không đồng bộ plan.txt cũ.
5. Không đặt lại deadline 20/12 nếu người học không yêu cầu.
