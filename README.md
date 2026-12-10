# CrossNext Lite

Firmware riêng cho máy đọc sách **Xteink X4 Pro**: gọn nhẹ, chỉ giữ những gì thật sự dùng, làm cho người đọc sách và truyện tiếng Việt.

## Tính năng

**Đọc**
- EPUB, TXT và truyện tranh XTC/XTCH
- Hết tập tự mở tập sau
- Thống kê đọc, trích dẫn, từ vựng

**Lịch âm**
- Ngày âm hiện ngay trong lịch tháng, kèm ngày lễ
- Ngày giỗ, sinh nhật riêng ghi trong `/lich-am.txt` trên thẻ nhớ:
  ```
  15/3 Giỗ ông nội
  DL 20/5 Sinh nhật mẹ
  ```
  Dòng thường là ngày âm, dòng có `DL` là ngày dương.

**Màn hình chờ Today**
- Mức pin, đồng hồ lớn chạy cả ngày đêm (pin dưới 20% thì ngày tháng thế chỗ), ngày dương và âm, ngày lễ sắp tới, thời tiết và chất lượng không khí Hà Nội (AQI kiểu Mỹ, trên 150 thì nhắc đeo khẩu trang), việc cần làm
- Giá Bitcoin và vàng SJC kèm đường giá một tuần, cập nhật ba giờ một lần. Đổi trong **Apps → Prices**: tối đa bốn thứ, gồm coin, vàng, bạc, USD, VN-Index và mã cổ phiếu Việt Nam
- Lịch hẹn Google Calendar và việc Google Tasks, đồng bộ hai chiều với To Do ([cách bật](tools_local/google-sync/README.md))
- Tự sang ngày lúc nửa đêm, tự lấy thời tiết lúc 6 giờ sáng qua Wi-Fi đã lưu
- Bật ở **Settings → Display → Sleep Screen → Today**

**Comics**
- Đọc tiếp tập đang dở, tải 5 tập kế từ máy chủ truyện ở nhà, xoá tập đã đọc
- Tự lật trang sau 5 đến 30 giây: vuốt từ mép dưới lên khi đang đọc `.xtch`

**QR Codes**
- Mã nhận tiền VietQR của mọi tài khoản ngân hàng, tạo ngay trên máy, không cần mạng. Vuốt ngang để đổi mã
- Mã Wi-Fi cho khách quét là vào mạng, mật khẩu ghi ngay dưới mã cho máy không quét được
- Thêm trong app, hoặc ghi vào `/qr.txt` trên thẻ nhớ, mỗi dòng một mã:
  ```
  MB 0123456789 Chi tiêu
  Vietcombank 9876543210 Quỹ nhà
  Wi-Fi khách = WIFI:T:WPA;S:ten-mang;P:mat-khau;;
  ```
  Dòng có dấu ` = ` là mã bất kỳ: tên, rồi nội dung mã.

**Discord**
- **Mentions**: mọi tin tag bạn hoặc trả lời bạn, ở mọi kênh relay đọc được, kèm tin gốc mà nó trả lời. Mở app là thấy ngay danh sách này; tin mới được đánh dấu, mở một tin là có nút Reply để trả lời ngay
- **Other channels**: mọi kênh bot đọc được, kênh có tin mới nhất lên đầu; đọc và gửi tin ở kênh nào cũng được
- Đọc và nhắn vào một kênh Discord qua relay riêng của bạn, gõ tiếng Việt bằng Telex. Tin mới được kiểm tra mỗi phút khi app đang mở
- Cần file `/discord.json` trên thẻ nhớ: `{"url": "https://…", "key": "…", "title": "#kênh"}`

**Tiện ích**: ghi chú, việc cần làm, đồng hồ, máy tính, bộ đếm, hình nền

**Trò chơi**: Tiến lên miền Nam (đếm lá, ba máy), cờ vua, cờ đam, cờ vây, Othello, Connect Four, Battleship, Sudoku, Kakuro (đề sinh ngay trên máy, luôn một đáp án duy nhất), Minesweeper, Picross, Wordle, 2048, Solitaire, Hearts

## Cài đặt

Lần đầu: chép `CrossNext-X4PRO-OTA.bin` từ [bản phát hành mới nhất](../../releases/latest) vào thẻ nhớ, rồi chọn file đó trong **Settings → Device → Update firmware**.

Từ đó về sau: **Settings → Device → Check for Updates**. Máy tải qua Wi-Fi và chỉ cài bản có chữ ký đúng.

Nếu bản mới không khởi động được, máy tự quay về bản cũ.

## Build

```sh
pio run -e gh_release_x4pro
scripts_local/publish_lite.sh "Có gì mới"   # cần khoá ký
```

### Đánh số phiên bản

`MAJOR.MINOR.PATCH`, mỗi lần phát hành chỉ tăng một bậc, các số sau nó về 0:

| Số | Tăng khi | Ví dụ |
|---|---|---|
| PATCH | chỉ sửa lỗi hoặc chỉnh nhỏ, không có gì mới để học | 1.3.0 → 1.3.1 |
| MINOR | thêm tính năng hoặc đổi cách dùng một phần | 1.3.1 → 1.4.0 |
| MAJOR | thay đổi phá vỡ: phải cài lại qua thẻ nhớ, mất dữ liệu cũ, hoặc làm lại toàn bộ giao diện | 1.4.0 → 2.0.0 |

Số nằm ở `version` trong mục `[crossplay]` của `platformio.ini`. `publish_lite.sh` từ chối số nhảy cóc.

## Giấy phép

[MIT](LICENSE). Phát triển từ CrossNext, CrossPlay và CrossPoint Reader; thành phần của bên thứ ba ghi trong [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
