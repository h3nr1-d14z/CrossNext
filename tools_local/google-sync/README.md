# Google Calendar và Google Tasks

Máy đọc lấy lịch và việc cần làm qua một Apps Script chạy trong chính tài khoản Google của bạn.

1. Mở <https://script.google.com>, chọn **New project**, xoá hết mã có sẵn và dán nội dung `Code.gs` vào.
2. Ở cột trái, cạnh **Services**, bấm **+**, chọn **Google Tasks API**, bấm **Add**.
3. Bấm **Save**, chọn hàm `test` ở thanh trên rồi bấm **Run** và cấp quyền. Google cảnh báo ứng dụng chưa được xác minh vì đây là script của riêng bạn: chọn **Advanced**, rồi **Go to … (unsafe)**.
4. Bấm **Deploy**, **New deployment**, loại **Web app**. **Execute as**: *Me*. **Who has access**: *Anyone*. Bấm **Deploy** và chép link kết thúc bằng `/exec`.
5. Lưu link đó thành một dòng trong file `google-sync.txt` ở thư mục gốc của thẻ nhớ.  Màn hình chờ báo "Google: …" khi còn thiếu gì.

**Link này là bí mật**: ai có nó đều đọc được lịch và sửa được việc của bạn. Lỡ lộ thì vào **Deploy**, **Manage deployments**, **Archive**, rồi tạo deployment mới.

Khi `Code.gs` có bản mới: dán đè vào script cũ, bấm **Save**, rồi **Deploy**, **Manage deployments**, bút chì, **Version: New version**, **Deploy**. Link giữ nguyên.

Cách đồng bộ:

- Việc chưa xong ở mọi danh sách Google Tasks nằm trong danh sách việc lẻ của To Do. Việc thêm trên máy vào danh sách mặc định của Google.
- Việc được đánh dấu hoặc xoá trên máy thành *đã hoàn thành* trên Google, không bao giờ bị xoá hẳn. Sửa chữ một việc trên máy thì việc cũ thành hoàn thành và có thêm một việc mới.
- Máy đồng bộ khi vào màn hình chờ Today (cách lần trước ít nhất 30 phút, hoặc ngay khi có thay đổi trên máy) và tự đồng bộ mỗi 3 giờ từ 6:00.
- Nút xoay ở đầu To Do List và nút **Sync** trong Calendar đồng bộ ngay.
- Calendar có lịch từ một tháng trước đến ba tháng tới, kèm việc đến hạn trong ngày. Google chỉ cho lấy ngày đến hạn của việc, không có giờ.
- Nút lịch ở mỗi việc trong To Do List đặt hoặc bỏ ngày đến hạn. **Add** trong Calendar thêm việc vào ngày đang chọn. Cả hai gửi lên Google ở lần đồng bộ sau.
