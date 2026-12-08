// CrossNext: Google Calendar + Google Tasks cho màn hình chờ.
// Cài đặt: xem README.md cùng thư mục. Cần bật dịch vụ "Google Tasks API".
const ZONE = 'Asia/Ho_Chi_Minh', OFFSET = '+07:00', BACK = 31, DAYS = 124, MAX_EVENTS = 250, MAX_TASKS = 60, NO_DUE = '9999', DAY = 86400000;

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
  applyChanges(request.done || [], request.added || [], request.addedDue || [], request.moved || []);
  return {v: 1, rev: 3, events: events(), tasks: openTasks().slice(0, MAX_TASKS).map(t => [t.id, t.title, t.due === NO_DUE ? '' : t.due.slice(0, 10)])};
}

function clip(text, max) {
  return Array.from(String(text || '').replace(/\s+/g, ' ').trim()).slice(0, max).join('');
}

function midnight(day) {
  return new Date(day + 'T00:00:00' + OFFSET).getTime();
}

// Từ một tháng trước đến ba tháng tới. Mỗi dòng: ngày, phút bắt đầu, phút kết thúc, tên; cả ngày là 0 đến 1440.
function events() {
  const today = midnight(Utilities.formatDate(new Date(), ZONE, 'yyyy-MM-dd'));
  const from = today - BACK * DAY, scriptZone = Session.getScriptTimeZone();
  const out = [], seen = {};
  const calendars = CalendarApp.getAllCalendars().filter(c => c.isSelected() && !c.isHidden() && !/#holiday@/.test(c.getId()));
  for (const c of calendars) for (const ev of c.getEvents(new Date(from), new Date(from + DAYS * DAY))) {
    if (ev.getMyStatus() === CalendarApp.GuestStatus.NO) continue;
    const title = clip(ev.getTitle(), 60) || '(không tên)', all = ev.isAllDayEvent();
    const date = d => midnight(Utilities.formatDate(d, scriptZone, 'yyyy-MM-dd'));
    const start = all ? date(ev.getAllDayStartDate()) : ev.getStartTime().getTime();
    const end = all ? date(ev.getAllDayEndDate()) : ev.getEndTime().getTime();
    // Sự kiện nhiều ngày có một dòng cho mỗi ngày.
    for (let n = Math.max(0, Math.floor((start - from) / DAY)); n < DAYS; n++) {
      const day = from + n * DAY;
      if (day >= end && day > start) break;
      const row = [Utilities.formatDate(new Date(day), ZONE, 'yyyy-MM-dd'), Math.max(0, Math.round((start - day) / 60000)),
                   Math.min(1440, Math.round((end - day) / 60000)), title];
      // Một lịch hẹn có thể nằm ở nhiều lịch.
      const key = row.join('|');
      if (!seen[key]) out.push(row);
      seen[key] = true;
      if (end <= day + DAY) break;
    }
  }
  out.sort((a, b) => a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : a[1] - b[1] || a[2] - b[2]);
  // Quá nhiều thì bỏ ngày đã qua trước, rồi đến ngày xa nhất.
  const now = Utilities.formatDate(new Date(), ZONE, 'yyyy-MM-dd');
  const coming = out.filter(e => e[0] >= now).slice(0, MAX_EVENTS), past = out.filter(e => e[0] < now);
  return past.slice(Math.max(0, past.length - (MAX_EVENTS - coming.length))).concat(coming);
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
        if (title && t.status !== 'completed') out.push({id: list.id + '/' + t.id, title: title, due: t.due || NO_DUE, pos: t.position});
      }
      page = r.nextPageToken;
    } while (page);
  }
  return out.map((t, n) => [t, n]).sort((a, b) => a[0].due < b[0].due ? -1 : a[0].due > b[0].due ? 1 : a[1] - b[1]).map(x => x[0]);
}

// Đã xoá ở nơi khác, hoặc mã cũ, thì bỏ qua; lỗi khác phải báo, để máy gửi lại.
function change(id, edit) {
  const [list, task] = String(id).split('/');
  try {
    edit(list, task);
  } catch (err) {
    if (!/not found|invalid|404/i.test(String(err))) throw err;
  }
}

function dueOf(day) {
  return day + 'T00:00:00.000Z';
}

function setDue(list, task, day) {
  if (day) {
    Tasks.Tasks.patch({due: dueOf(day)}, list, task);
    return;
  }
  const now = Tasks.Tasks.get(list, task);
  delete now.due;
  Tasks.Tasks.update(now, list, task);
}

function applyChanges(done, added, addedDue, moved) {
  for (const id of done) change(id, (list, task) => Tasks.Tasks.patch({status: 'completed'}, list, task));
  for (const [id, day] of moved) change(id, (list, task) => setDue(list, task, day));
  if (!added.length) return;
  // Máy gửi lại khi không nhận được trả lời: không thêm việc đang có sẵn.
  const have = new Set(openTasks().map(t => t.title));
  for (let n = 0; n < added.length; n++) {
    const title = clip(added[n], 200), task = {title: title};
    if (addedDue[n]) task.due = dueOf(addedDue[n]);
    if (title && !have.has(clip(title, 120))) Tasks.Tasks.insert(task, '@default');
  }
}
