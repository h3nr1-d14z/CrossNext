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
- Đồng hồ lớn (6h sáng đến nửa đêm), ngày dương và âm, ngày lễ sắp tới, thời tiết Hà Nội, việc cần làm
- Tự sang ngày lúc nửa đêm, tự lấy thời tiết lúc 6 giờ sáng qua Wi-Fi đã lưu
- Bật ở **Settings → Display → Sleep Screen → Today**

**Tiện ích**: ghi chú, việc cần làm, đồng hồ, máy tính, bộ đếm, hình nền

**Trò chơi**: cờ vua, cờ đam, cờ vây, Othello, Connect Four, Battleship, Sudoku, Minesweeper, Picross, Wordle, 2048, Solitaire, Hearts

## Cài đặt

Lần đầu: chép `CrossNext-X4PRO-OTA.bin` từ [bản phát hành mới nhất](../../releases/latest) vào thẻ nhớ, rồi chọn file đó trong **Settings → Device → Update firmware**.

Từ đó về sau: **Settings → Device → Check for Updates**. Máy tải qua Wi-Fi và chỉ cài bản có chữ ký đúng.

Nếu bản mới không khởi động được, máy tự quay về bản cũ.

## Build

```sh
pio run -e gh_release_x4pro
scripts_local/publish_lite.sh "Có gì mới"   # cần khoá ký
```

## Giấy phép

[MIT](LICENSE). Phát triển từ CrossNext, CrossPlay và CrossPoint Reader; thành phần của bên thứ ba ghi trong [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
