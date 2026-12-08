// CrossNext: Google Calendar + Google Tasks cho màn hình chờ.
// Cài đặt: xem README.md cùng thư mục. Cần bật dịch vụ "Google Tasks API".
const ZONE = 'Asia/Ho_Chi_Minh', OFFSET = '+07:00', DAYS = 3, MAX_EVENTS = 24, MAX_TASKS = 60;

// Bấm Run hàm này một lần để cấp quyền và xem thử kết quả.
function test() {
  const r = sync({});
  console.log('Lịch: ' + r.events.length + ', việc: ' + r.tasks.length);
  console.log(JSON.stringify(r, null, 1));
}

function doPost(e) {
  let out;
  const lock = LockService.getUserLock();
  try {
    lock.waitLock(8000);
    out = sync(JSON.parse(e.postData.contents));
  } catch (err) {
    out = {error: String(err).slice(0, 120)};
  } finally {
    lock.releaseLock();
  }
  return ContentService.createTextOutput(JSON.stringify(out)).setMimeType(ContentService.MimeType.JSON);
}

function sync(request) {
  applyChanges(request.done || [], request.added || []);
  return {v: 1, events: events(), tasks: openTasks().slice(0, MAX_TASKS).map(t => [t.id, t.title])};
}

function clip(text, max) {
  return Array.from(String(text || '').replace(/\s+/g, ' ').trim()).slice(0, max).join('');
}

function events() {
  const today = Utilities.formatDate(new Date(), ZONE, 'yyyy-MM-dd');
  const out = [];
  const calendars = CalendarApp.getAllCalendars().filter(c => c.isSelected() && !c.isHidden() && !/#holiday@/.test(c.getId()));
  for (let n = 0; n < DAYS; n++) {
    const from = new Date(new Date(today + 'T00:00:00' + OFFSET).getTime() + n * 86400000);
    const to = new Date(from.getTime() + 86400000);
    const day = Utilities.formatDate(from, ZONE, 'yyyy-MM-dd');
    const list = [], seen = {};
    for (const c of calendars) for (const ev of c.getEvents(from, to)) {
      if (ev.getMyStatus() === CalendarApp.GuestStatus.NO) continue;
      const title = clip(ev.getTitle(), 80) || '(không tên)', all = ev.isAllDayEvent();
      const start = all || ev.getStartTime() < from ? 0 : Math.round((ev.getStartTime() - from) / 60000);
      const end = all || ev.getEndTime() > to ? 1440 : Math.round((ev.getEndTime() - from) / 60000);
      // Cả ngày: 0 đến 1440. Một lịch hẹn có thể nằm ở nhiều lịch.
      const key = [start, end, title].join('|');
      if (seen[key]) continue;
      seen[key] = true;
      list.push([day, start, end, title]);
    }
    list.sort((a, b) => a[1] - b[1] || a[2] - b[2]);
    out.push(...list);
  }
  return out.slice(0, MAX_EVENTS);
}

// Việc chưa xong ở mọi danh sách: có hạn trước, theo ngày, rồi đến việc không hạn.
function openTasks() {
  const out = [];
  for (const list of (Tasks.Tasklists.list({maxResults: 20}).items || [])) {
    let page;
    do {
      const r = Tasks.Tasks.list(list.id, {showCompleted: false, maxResults: 100, pageToken: page});
      for (const t of (r.items || [])) {
        const title = clip(t.title, 120);
        if (title && t.status !== 'completed') out.push({id: list.id + '/' + t.id, title: title, due: t.due || '9999', pos: t.position});
      }
      page = r.nextPageToken;
    } while (page);
  }
  return out.map((t, n) => [t, n]).sort((a, b) => a[0].due < b[0].due ? -1 : a[0].due > b[0].due ? 1 : a[1] - b[1]).map(x => x[0]);
}

function applyChanges(done, added) {
  for (const id of done) {
    const [list, task] = String(id).split('/');
    try {
      Tasks.Tasks.patch({status: 'completed'}, list, task);
    } catch (err) {
      // Đã xoá ở nơi khác, hoặc mã cũ, thì bỏ qua; lỗi khác phải báo, để máy gửi lại.
      if (!/not found|invalid|404/i.test(String(err))) throw err;
    }
  }
  if (!added.length) return;
  // Máy gửi lại khi không nhận được trả lời: không thêm việc đang có sẵn.
  const have = new Set(openTasks().map(t => t.title));
  for (const text of added) {
    const title = clip(text, 200);
    if (title && !have.has(clip(title, 120))) Tasks.Tasks.insert({title: title}, '@default');
  }
}
