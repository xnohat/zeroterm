# zeroterm

Terminal siêu nhẹ cho **M5Stack CardputerZero** (màn hình 320×170, bàn phím 46 phím).

- Viết bằng C, vẽ thẳng lên framebuffer `/dev/fb0`. Không dùng X/Wayland, LVGL hay SDL.
- File chạy khoảng **265 KB**, RAM khi chạy khoảng **2 MB**, gần như 0% CPU khi rảnh.
- 7 cỡ chữ, đổi ngay bằng phím tắt. Hiển thị tiếng Việt và chữ Trung, Nhật, Hàn.
- Chọn, copy và dán ngay trên terminal, có lịch sử clipboard.
- Một phím tắt bật web server nhỏ và hiện **mã QR**. Quét bằng điện thoại để mở trang quản lý clipboard: gửi chữ từ điện thoại sang máy, copy từ máy về điện thoại, hoặc gõ thẳng vào terminal.
- Giao diện có 5 ngôn ngữ: English, Tiếng Việt, 中文, 日本語, 한국어.

> English: [README.md](README.md)

---

## Mục lục

1. [Cài đặt](#cài-đặt)
2. [Mở app](#mở-app)
3. [Bàn phím CardputerZero và phím bổ trợ](#bàn-phím-cardputerzero-và-phím-bổ-trợ)
4. [Bảng phím tắt](#bảng-phím-tắt)
5. [Cỡ chữ](#cỡ-chữ)
6. [Cuộn lại màn hình](#cuộn-lại-màn-hình)
7. [Chọn và copy](#chọn-và-copy)
8. [Dán](#dán)
9. [Link](#link)
10. [Web clipboard qua mã QR](#web-clipboard-qua-mã-qr)
11. [Clipboard từ dòng lệnh: ztcopy và ztpaste](#clipboard-từ-dòng-lệnh-ztcopy-và-ztpaste)
12. [Ngôn ngữ](#ngôn-ngữ)
13. [Gõ tiếng Việt (Telex / VNI)](#gõ-tiếng-việt-telex--vni)
14. [File cấu hình](#file-cấu-hình)
15. [Build từ mã nguồn](#build-từ-mã-nguồn)
16. [Cấu trúc mã nguồn](#cấu-trúc-mã-nguồn)
17. [Xử lý sự cố](#xử-lý-sự-cố)
18. [Bảo mật](#bảo-mật)
19. [Tài liệu tham khảo](#tài-liệu-tham-khảo)

---

## Cài đặt

### Cài từ file .deb

Tải file `zeroterm_<phiên bản>_arm64.deb` ở mục Releases (hoặc tự build, xem bên dưới), chép sang máy rồi chạy:

```bash
sudo apt install ./zeroterm_0.1.0_arm64.deb
systemctl --user restart APPLaunch     # để launcher hiện icon ZeroTerm
```

Launcher M5 chỉ đọc danh sách app lúc khởi động, nên sau khi cài hoặc cập nhật phải restart `APPLaunch` thì icon mới xuất hiện.

Gói cài các file sau:

| Đường dẫn | Nội dung |
|---|---|
| `/usr/share/APPLaunch/bin/zeroterm` | file chạy |
| `/usr/share/APPLaunch/applications/zeroterm.desktop` | mục trong launcher |
| `/usr/share/APPLaunch/share/images/zeroterm.png` | icon |
| `/usr/share/zeroterm/wide-*.bin` | font chữ Trung, Nhật, Hàn (chỉ đọc khi cần) |
| `/usr/bin/zeroterm`, `/usr/bin/ztcopy`, `/usr/bin/ztpaste`, `/usr/bin/ztopen` | lệnh dùng trong shell |

Gói phụ thuộc `libc6` và `libqrencode4` (có sẵn trên image của CardputerZero).

### Gỡ cài đặt

```bash
sudo apt remove zeroterm
systemctl --user restart APPLaunch
```

Lịch sử clipboard và cấu hình nằm trong thư mục home nên không bị xoá (xem [File cấu hình](#file-cấu-hình)).

---

## Mở app

- **Từ launcher:** lướt carousel tới icon **ZeroTerm** rồi bấm Enter.
- **Thoát:** gõ `exit` (hoặc Ctrl+D) trong shell. Cũng có thể **giữ Esc 3 giây** để về màn hình chính như mọi app khác, hoặc bấm Fn+H rồi X.
- **Chạy một lệnh cụ thể thay vì shell:**
  ```bash
  zeroterm -e htop
  ```

zeroterm mở login shell của user (thường là `bash`) trong thư mục home, đặt `TERM=xterm-256color` và biến `ZEROTERM=<phiên bản>` để script nhận biết đang chạy trong zeroterm.

---

## Bàn phím CardputerZero và phím bổ trợ

Bàn phím không có phím mũi tên riêng. Các phím di chuyển nằm ở lớp **Fn**:

| Phím | Tác dụng |
|---|---|
| Fn + F / X / Z / C | Lên / Xuống / Trái / Phải |
| Fn + K / N | Home / End |
| Fn + L / M | Page Up / Page Down |
| Fn + Backspace | Delete |
| Fn + 1 … 0, Fn + O / P | F1 … F10, F11 / F12 |
| Fn + H | Mở bảng trợ giúp của zeroterm |
| Fn + U / I | Giảm / tăng độ sáng |
| Fn + A / S / D | Tắt tiếng / giảm / tăng âm lượng |
| Sym + phím | Ký hiệu in màu xanh trên phím (`! @ # / ? { }` …) |

**Ctrl, Alt, Shift dính (sticky):** ngoài cách giữ phím như bình thường, zeroterm cho phép:

- **Chạm 1 lần** (không gõ gì kèm): phím bổ trợ áp cho **phím kế tiếp**. Ví dụ chạm Ctrl rồi bấm C sẽ gửi Ctrl+C.
- **Chạm 2 lần:** **khoá** phím bổ trợ cho tới khi chạm lần nữa.
- Góc trên bên phải hiện nhãn **SHIFT / CTRL / ALT**: nền vàng là áp cho phím kế tiếp, nền cam có chữ **LOCK** là đang khoá (chạm phím đó thêm lần nữa để tắt). Nhãn xanh lá **WEB** nghĩa là web clipboard đang bật.

---

## Bảng phím tắt

Phím tắt của zeroterm đều dùng **Alt**, nên Ctrl+C, Ctrl+V… vẫn được gửi nguyên cho chương trình trong terminal.

| Phím tắt | Tác dụng |
|---|---|
| **Alt+Q** | Bật web clipboard và hiện mã QR |
| **Alt+S** | Vào chế độ chọn và copy |
| **Alt+V** | Dán clipboard hiện tại |
| **Alt+1** (hoặc Alt+-) | Chữ nhỏ hơn |
| **Alt+2** (hoặc Alt+=) | Chữ to hơn |
| Ctrl+Shift+C / Ctrl+Shift+V | Giống Alt+S / Alt+V (quen tay từ máy tính) |
| **Fn+H** | Bảng trợ giúp |
| **Alt+U** | Chế độ cuộn (phím đơn, xem [Cuộn lại màn hình](#cuộn-lại-màn-hình)) |
| **Alt+F** | Tìm trong lịch sử cuộn (từ khóa hoặc regex) |
| **Alt+O** | Chọn link trên màn hình và mở bằng ZeroBrowser (xem [Link](#link)) |
| **Alt+T** | Tab mới: thêm một shell, mở ở thư mục hiện tại (tối đa 8) |
| **Alt+Z** | Bật / tắt gõ tiếng Việt (góc trên phải hiện `VN` hoặc `VNI`) |
| **Alt+K** | Đổi Telex ↔ VNI (đồng thời bật gõ tiếng Việt) |
| **Alt+N** / **Alt+P** | Tab sau / tab trước (góc trên phải hiện `2/3`; gõ `exit` để đóng tab). Mỗi tab giữ cỡ chữ riêng |
| Fn+L / Fn+M | Cuộn lại / cuộn tới một trang (ngoài vim, htop…) |
| Shift + Fn+L / Fn+M | Cuộn trang kể cả khi đang trong vim, less… |
| Alt hoặc Shift + Fn+F / Fn+X | Cuộn từng dòng |

**Trong bảng trợ giúp (Fn+H):**

| Phím | Tác dụng |
|---|---|
| Q / S / U / F / O / V / T / 1 / 2 | Giống các phím tắt Alt ở trên |
| L | Đổi ngôn ngữ giao diện |
| Mũi tên / Tab | Chọn tab trong danh sách tab (cuối menu: số, chương trình đang chạy, `*` = tab hiện tại) |
| Enter | Chuyển sang tab đã chọn |
| W | Đóng tab đã chọn |
| X | Thoát zeroterm |
| Esc hoặc phím khác | Đóng bảng trợ giúp |

### Các phím Alt bị lấy khỏi bash

zeroterm giữ Alt+Q, S, U, F, O, V, T, N, P, Z, K, 1, 2 cho mình, nên bash (readline) không nhận được các phím này. Có hai phím hay dùng trong bash:

- **Alt+F** (`forward-word`): đưa con trỏ tới cuối từ kế tiếp của lệnh đang gõ. Con trỏ ở đầu `git commit -m "sua loi"`, mỗi lần bấm nhảy `git|` → `git commit|` → `git commit -m|` → `"sua|` …. Chữ và số là một từ; dấu cách, `-`, `"`, `/`, `.` là chỗ ngắt.
- **Alt+U** (`upcase-word`): viết hoa phần còn lại của từ (`hello` → `HELLO`).

Các phím readline cùng nhóm vẫn dùng bình thường: **Alt+B** lùi một từ, **Alt+D** xóa từ phía sau, **Alt+Backspace** xóa từ phía trước, **Ctrl+A / Ctrl+E** về đầu / cuối dòng.

Muốn dùng lại hai phím bị lấy:

1. **Bấm Esc, thả ra, rồi bấm chữ.** Readline hiểu Esc + phím giống hệt Alt + phím đó: Esc F = nhảy tới một từ, Esc U = viết hoa từ.
2. **Ctrl + Fn+C / Ctrl + Fn+Z** (Ctrl+→ / Ctrl+←): nhảy tới / lùi một từ; `/etc/inputrc` của Debian đã gán sẵn.

---

## Cỡ chữ

Bấm **Alt+1** / **Alt+2** để đổi giữa 7 cỡ. Góc dưới hiện tên cỡ chữ và số cột × dòng. Cỡ đang dùng được lưu lại cho lần mở sau.

| Cỡ | Cột × dòng | Ghi chú |
|---|---|---|
| 5x9 | 64 × 18 | rất nhỏ, xem được nhiều nội dung nhất |
| 6x12 | 53 × 14 | **mặc định**, cân bằng giữa độ rõ và lượng chữ |
| 8x14 | 40 × 12 | |
| 8x16 | 40 × 10 | |
| 10x20 | 32 × 8 | |
| 12x24 | 26 × 7 | |
| 16x32 | 20 × 5 | chữ rất to |

Font chữ Latin là Terminus. Chữ có dấu tiếng Việt và cỡ 5x9 lấy từ DejaVu Sans Mono. Chữ Trung, Nhật, Hàn lấy từ Noto Sans CJK và chiếm 2 ô; font này chỉ được nạp (mmap) khi màn hình có ký tự CJK, nên không dùng thì không tốn RAM.

Khi đổi cỡ, zeroterm báo kích thước mới cho chương trình đang chạy (SIGWINCH), nên vim, htop, tmux tự vẽ lại cho vừa.

---

## Cuộn lại màn hình

zeroterm giữ **600 dòng** đã trôi khỏi màn hình.

- **Alt+U**: chế độ cuộn. Lùi lại một trang rồi nhận phím đơn, không cần giữ Fn:

  | Phím | Tác dụng |
  |---|---|
  | F / K / ↑ | Lên một dòng |
  | X / J / ↓ | Xuống một dòng |
  | Z / B / U / PgUp | Lên một trang |
  | C / Space / D / PgDn | Xuống một trang |
  | G / Shift+G | Dòng cũ nhất / về cuối |
  | / hoặc ? | Tìm lên dòng cũ hơn / xuống dòng mới hơn |
  | N / Shift+N | Kết quả kế tiếp / kết quả trước |
  | < / > | Kết quả phía trên (cũ hơn) / phía dưới (mới hơn) |
  | Q / Esc / Enter | Thoát chế độ cuộn |
  | phím khác | Thoát chế độ cuộn và gõ luôn phím đó |

- **Fn+L** (Page Up) / **Fn+M** (Page Down): cuộn từng trang. Khi đang ở trong chương trình toàn màn hình như vim, less, htop thì Page Up/Down được gửi cho chương trình đó; muốn cuộn thì giữ thêm **Shift**.
- **Alt** hoặc **Shift + Fn+F / Fn+X**: cuộn từng dòng.
- Khi đang cuộn lại, góc trên bên trái hiện nhãn tím **SCROLL n/tổng** và mép phải có thanh cuộn. Chương trình in thêm chữ cũng không kéo bạn xuống nữa, nên vẫn đọc được trong lúc nó chạy. Gõ phím là về cuối.
- **Tìm kiếm:** bấm **/** trong chế độ cuộn, hoặc **Alt+F** ở bất kỳ đâu. Gõ từ khóa hoặc regex mở rộng (POSIX ERE, thêm `\w \s \b \< \> \d`); kết quả cập nhật ngay khi gõ. Mọi chỗ khớp trên màn hình được tô vàng, chỗ đang chọn tô cam, nhãn hiện `[3/17]`. **<** nhảy tới chỗ khớp phía trên (cũ hơn), **>** tới chỗ khớp phía dưới (mới hơn), dùng được cả khi đang gõ lẫn sau Enter; muốn tìm đúng ký tự `<` hoặc `>` thì viết `[<]` hoặc `[>]`. **Enter** giữ kết quả (sau đó **n / N** hoặc **< / >** nhảy qua lại), **Esc** hủy, **Backspace** khi ô trống cũng hủy, **Ctrl+U** xóa ô. Gõ chữ thường thì không phân biệt hoa thường; có chữ hoa thì phân biệt. Gõ không dấu thì tìm được cả chữ có dấu: `tieng viet` khớp "tiếng việt", `d` khớp "đ"; gõ có dấu thì chỉ khớp đúng dấu đó. Tìm hết thì quay vòng lại. Regex sai thì ô tìm chuyển đỏ. Ví dụ: `error`, `warn|fail`, `^\$ `, `[0-9]+ files`, `\bfoo\w*`.
- Chương trình toàn màn hình (less, man, vim, htop…) không có lịch sử cuộn ở đây; bên trong chúng, phím cuộn gửi sự kiện cuộn chuột nếu chương trình dùng chuột, nếu không thì gửi mũi tên ↑/↓.

---

## Chọn và copy

1. Bấm **Alt+S**. Con trỏ chọn màu vàng xuất hiện ở vị trí con trỏ terminal (hoặc ở dòng đang xem nếu đang cuộn lại).
2. Di chuyển con trỏ đến điểm đầu đoạn cần copy.
3. Bấm **v** (hoặc Space) để bắt đầu đánh dấu theo ký tự, hoặc **V** (Shift+V) để đánh dấu theo cả dòng.
4. Di chuyển tới điểm cuối. Vùng được chọn tô màu xanh.
5. Bấm **Enter** (hoặc **y**) để copy. Góc dưới báo số ký tự đã copy.

Phím trong chế độ chọn:

| Phím | Tác dụng |
|---|---|
| Fn+F/X/Z/C, hoặc f/x/z/c, hoặc k/j/h/l | Lên / xuống / trái / phải |
| w / b | Nhảy tới từ kế tiếp / từ trước |
| 0 / $ (hoặc Fn+K / Fn+N) | Đầu dòng / cuối dòng |
| Fn+L / Fn+M | Lên / xuống một trang (tự cuộn vào lịch sử) |
| g / G | Lên dòng cũ nhất trong lịch sử / xuống dòng cuối |
| v hoặc Space | Bật/tắt đánh dấu theo ký tự |
| V | Bật/tắt đánh dấu theo dòng |
| Enter hoặc y | Copy và thoát chế độ chọn |
| Esc hoặc q | Thoát, không copy |

Khoảng trắng thừa cuối mỗi dòng được bỏ đi. Mỗi lần copy tạo một mục mới trong lịch sử clipboard. Nếu nội dung trùng với một mục cũ thì mục cũ được đưa lên đầu, không tạo bản sao.

**Copy từ chương trình trong terminal (OSC 52):** vim, neovim, tmux và các chương trình hỗ trợ OSC 52 copy thẳng vào clipboard của zeroterm. Ví dụ trong tmux:

```
set -g set-clipboard on
```

---

## Dán

- **Alt+V** dán clipboard hiện tại (mục mới nhất) vào terminal.
- Dán dùng chế độ *bracketed paste* khi chương trình hỗ trợ (bash, zsh, vim…), nên dán nhiều dòng **không tự chạy** từng dòng. Ký tự Esc trong nội dung dán bị lọc bỏ để nội dung dán không thể giả lệnh điều khiển.
- Muốn dán một mục cũ hơn: mở web clipboard, bấm **Gõ vào terminal** ở mục đó, hoặc **Đặt làm hiện tại** rồi bấm Alt+V.

---

## Link

**Alt+O** (hoặc **O** trong chế độ cuộn) tìm các link `http://`, `https://` trên màn hình. Link đang chọn tô xanh lá, các link khác xanh dương, thanh dưới cùng hiện địa chỉ đầy đủ. Link dài tới sát mép phải thì được nối tiếp sang dòng dưới, nên link dài (như link đăng nhập Claude Code) vẫn lấy đủ.

| Phím | Tác dụng |
|---|---|
| Tab, Fn+X / Fn+F, n / N, > / < | Link kế tiếp / trước đó |
| **Enter** (hoặc O) | Mở bằng [ZeroBrowser](https://github.com/xnohat/zerobrowser) |
| Y | Copy link |
| Esc / Q | Về terminal |

ZeroBrowser chiếm màn hình và bàn phím; thoát nó (Q) là quay lại terminal. Chương trình trong terminal vẫn chạy tiếp, clipboard dùng chung nên mã copy trong trình duyệt dán lại được bằng Alt+V.

Chương trình cũng mở link được: zeroterm đặt `BROWSER=ztopen`, nên `xdg-open URL` (và các tool theo `$BROWSER`, ví dụ `claude /login`) sẽ nhờ zeroterm mở. Thanh link hiện ra trước, bấm Enter để mở, Esc để từ chối. Lệnh `ztopen URL` làm việc này bằng tay.

`ztopen` cũng nhận file trên máy, ví dụ `ztopen anh.png` hay `ztopen baocao.pdf`: file được mở dạng `file://` trong zerobrowser (cũng hỏi xác nhận trước). Dùng để xem hình, vì terminal chữ không vẽ được hình (Claude Code ở terminal nào cũng chỉ hiện `[Image #1]`).

---

## Web clipboard qua mã QR

Dùng để chuyển chữ qua lại giữa điện thoại và CardputerZero, ví dụ dán mật khẩu Wi-Fi, một đường link hay một đoạn lệnh dài mà không phải gõ trên bàn phím nhỏ.

### Cách dùng

1. Máy và điện thoại phải **cùng mạng Wi-Fi**.
2. Bấm **Alt+Q**. Màn hình hiện mã QR và đường link dạng `http://192.168.1.93:8080/?t=abcd2345`.
3. Quét mã QR bằng camera điện thoại rồi mở link.
4. Bấm **Esc** để quay lại terminal. Web server **vẫn chạy**; nhãn xanh lá **WEB** ở góc trên bên phải cho biết server đang bật.
5. Bấm Alt+Q rồi **X** để tắt server. Server cũng **tự tắt sau 10 phút** không có ai dùng trang web.

### Trên trang web

- **Ô nhập + "Gửi vào clipboard":** gõ hoặc dán chữ từ điện thoại, gửi vào clipboard của máy. Sau đó bấm Alt+V trên máy để dán.
- **"Gõ vào terminal":** gửi chữ thẳng vào terminal như khi dán (cũng dùng bracketed paste).
- **Danh sách clipboard:** hiện tối đa 30 mục, mới nhất ở trên (viền xanh là mục hiện tại). Mỗi mục có các nút:
  - **Copy về máy này:** copy nội dung vào clipboard của điện thoại.
  - **Gõ vào terminal:** dán mục đó vào terminal.
  - **Đặt làm hiện tại:** đưa mục cũ lên đầu để Alt+V dán nó.
  - **Xoá.**
- Trang tự cập nhật mỗi 3 giây, nên chữ vừa copy trên máy sẽ hiện ngay trên điện thoại.
- Ngôn ngữ trang mặc định theo ngôn ngữ của zeroterm; có thể đổi ở góc trên bên phải (trình duyệt nhớ lựa chọn).
- Mục dài hơn 32 KB chỉ hiện phần đầu ("xem trước"), nhưng nút copy vẫn lấy toàn bộ nội dung. Mỗi mục tối đa 256 KB.

> **Lưu ý về nút copy:** trang chạy qua `http://` nên một số trình duyệt hạn chế quyền ghi clipboard. zeroterm có cách dự phòng chạy được trên hầu hết điện thoại; nếu vẫn bị chặn, trang sẽ báo và anh chọn văn bản bằng tay để copy.

### Cổng (port)

Mặc định là cổng **8080**. Nếu cổng đã bị dùng, zeroterm thử lần lượt 8081 … 8089. Muốn đổi cổng thì sửa `port=` trong [file cấu hình](#file-cấu-hình).

---

## Clipboard từ dòng lệnh: ztcopy và ztpaste

Hai lệnh này dùng chung clipboard với zeroterm và trang web, chạy được cả qua SSH:

```bash
cat ~/.ssh/id_ed25519.pub | ztcopy       # copy output của lệnh vào clipboard
ztpaste > note.txt                        # ghi clipboard ra file
ztpaste | sh                              # chạy đoạn lệnh vừa gửi từ điện thoại (cẩn thận!)
git log -1 --format=%H | ztcopy
```

Cách viết tương đương: `zeroterm --copy` và `zeroterm --paste`.

---

## Ngôn ngữ

Bấm **Fn+H** rồi **L** để chuyển vòng giữa **English → Tiếng Việt → 中文 → 日本語 → 한국어**. Lựa chọn được lưu lại và cũng là ngôn ngữ mặc định của trang web clipboard. Ngôn ngữ ban đầu là English.

---

## Gõ tiếng Việt (Telex / VNI)

zeroterm có sẵn bộ gõ tiếng Việt, nên mọi thứ chạy trong terminal (bash, nano, vim, Claude Code…) đều gõ được tiếng Việt, không cần cài gì thêm. CardputerZero không có X11/Wayland nên không dùng được ibus/fcitx.

- **Alt+Z** bật / tắt, **Alt+K** đổi giữa Telex và VNI. Lựa chọn được lưu lại.
- **Telex:** `aa` â, `aw` ă, `ee` ê, `oo` ô, `ow` ơ, `uw` / `w` ư, `uow` ươ, `dd` đ; dấu `s` sắc, `f` huyền, `r` hỏi, `x` ngã, `j` nặng, `z` xoá dấu. Ví dụ: `Vieejt Nam`, `dduowcj`, `nguwowif`.
- **VNI:** `6` mũ (â ê ô), `7` móc (ơ ư, `uo7` ươ), `8` trăng (ă), `9` đ; dấu `1` sắc, `2` huyền, `3` hỏi, `4` ngã, `5` nặng, `0` xoá dấu. Ví dụ: `Vie65t Nam`, `d9u7o7c5`.
- Gõ dấu cuối từ cũng được (`tieengs`, `hoaf` → hòa, gõ tiếp `n` → hoàn: dấu tự nhảy chỗ). Dấu đặt theo kiểu cũ (hòa, khỏe, thủy).
- Bấm dấu hai lần ra chính phím đó: `ass` → as, `aaa` → aa, `a11` → a1.
- Chỉ những từ có thể là âm tiết tiếng Việt mới bị đổi, nên đa số lệnh (`ls`, `git`, `make`, `cd ~/src`) vẫn nguyên. Từ như `test` vẫn thành `tét`: gõ lệnh, code hoặc dùng vim normal mode thì Alt+Z tắt đi.
- Bộ gõ sửa chữ bằng cách gửi Backspace (DEL) rồi gõ chữ mới, giống chế độ backspace của Unikey, nên chạy được với mọi chương trình coi DEL là "xoá một ký tự".

Engine (`src/vnime.c`) là một file độc lập, không phụ thuộc gì; app khác dùng lại được.

---

## File cấu hình

| File | Nội dung |
|---|---|
| `~/.config/zeroterm/config` | cài đặt (tự tạo khi đổi cỡ chữ hoặc ngôn ngữ) |
| `~/.local/share/zeroterm/clip/` | lịch sử clipboard, mỗi mục một file, giữ tối đa 30 mục |

Ví dụ `~/.config/zeroterm/config`:

```ini
font=6x12      # 5x9, 6x12, 8x14, 8x16, 10x20, 12x24, 16x32
lang=vi        # en, vi, zh, ja, ko
port=8080      # cổng web clipboard (1024-65535)
ime=telex      # telex hoặc vni
vn=1           # bật (1) / tắt (0) gõ tiếng Việt
```

Xoá toàn bộ lịch sử clipboard: `rm -rf ~/.local/share/zeroterm/clip`.

Biến môi trường (chủ yếu để phát triển/test):

| Biến | Ý nghĩa |
|---|---|
| `ZEROTERM_FB` | đường dẫn framebuffer (mặc định lấy `APPLAUNCH_LINUX_FBDEV_DEVICE`, nếu không có thì `/dev/fb0`). Có thể là một file thường để chạy off-screen. |
| `ZEROTERM_INPUT` | đọc phím từ một file hoặc FIFO chứa `struct input_event` thay vì `/dev/input/event*` |
| `ZEROTERM_DATA` | thư mục chứa `wide-*.bin` (font CJK) |

---

## Build từ mã nguồn

Build ngay trên CardputerZero (Debian 13 arm64):

```bash
git clone https://github.com/xnohat/zeroterm
cd zeroterm
make                 # tạo file ./zeroterm
make deb             # tạo zeroterm_0.1.0_arm64.deb
sudo make install    # hoặc cài thẳng, không qua .deb
```

Chỉ cần `gcc`, `make` và `python3` (để nhúng trang web vào file chạy). Không cần thư viện `-dev` nào: `libqrencode` được nạp bằng `dlopen` lúc vẽ mã QR.

Font đã được sinh sẵn và commit trong repo (`src/fonts.c`, `data/wide-*.bin`). Chỉ cần sinh lại khi muốn đổi font hoặc cỡ chữ:

```bash
python3 tools/mkfont.py src/fonts.c   # cần python3-pil và console-setup fonts
python3 tools/mkwide.py data          # cần fonts-noto-cjk, mất vài phút trên CM0
python3 tools/mkemoji.py NotoEmoji.ttf data   # rồi gộp emoji trắng đen (Noto Emoji, OFL)
```

### Test không cần màn hình

`tools/zt-test.py` chạy zeroterm với framebuffer giả (một file) và bàn phím giả (FIFO), gõ phím và chụp màn hình ra PNG, không đụng tới màn hình thật:

```python
import importlib.util
spec = importlib.util.spec_from_file_location("zt", "tools/zt-test.py")
zt = importlib.util.module_from_spec(spec); spec.loader.exec_module(zt)
t = zt.ZT()
t.type("ls -la\n")
t.key(zt.CODE['s'], ("ALT",))   # Alt+S
t.shot("/tmp/screen.png")
t.close()
```

---

## Cấu trúc mã nguồn

| File | Nội dung |
|---|---|
| `src/main.c` | vòng lặp `poll()`, vẽ màn hình, phím tắt, chế độ chọn, menu, màn QR, pty |
| `src/term.c` | bộ giả lập VT100/xterm: màu 256/truecolor, scroll region, alternate screen, bracketed paste, OSC 52, ký tự rộng |
| `src/fb.c` | vẽ lên framebuffer RGB565, tra glyph, font CJK mmap |
| `src/vnime.c` | bộ gõ tiếng Việt (Telex / VNI), độc lập |
| `src/input.c` | đọc evdev, bảng ký hiệu Sym của bàn phím tca8418, Ctrl/Alt/Shift dính, auto-repeat |
| `src/clip.c` | lưu clipboard dạng file, dùng chung giữa terminal, web và `ztcopy`/`ztpaste` |
| `src/http.c` | HTTP server một luồng, không chặn, chạy trong vòng lặp chính |
| `src/qr.c` | tạo mã QR qua `libqrencode` (dlopen) |
| `src/page.html` | trang web clipboard, được nhúng vào file chạy lúc build |
| `src/fonts.c` | font bitmap (sinh bởi `tools/mkfont.py`) |
| `data/wide-*.bin` | font CJK (sinh bởi `tools/mkwide.py`) và emoji trắng đen (`tools/mkemoji.py`, từ Noto Emoji) |
| `assets/` | icon và file `.desktop` cho launcher |

Thiết kế cho máy yếu:

- Một tiến trình, một luồng, ngủ trong `poll()`; chỉ thức dậy khi có output, có phím bấm hoặc có request web.
- Chỉ vẽ lại những ô thay đổi (cache theo từng ô), tối đa khoảng 60 khung hình/giây.
- Không có thư viện giao diện; font bitmap biên dịch sẵn vào file chạy.
- Web server và thư viện QR chỉ hoạt động khi người dùng bật.

---

## Xử lý sự cố

| Hiện tượng | Cách xử lý |
|---|---|
| Không thấy icon ZeroTerm trong launcher | `systemctl --user restart APPLaunch` sau khi cài |
| Màn QR báo "Không có mạng" | máy chưa có IP; kiểm tra Wi-Fi (`nmcli dev status`) |
| Điện thoại không mở được trang | điện thoại và máy phải cùng mạng; một số mạng công cộng, mạng khách chặn thiết bị nhìn thấy nhau |
| Trang báo "Liên kết hết hạn" | server đã tắt (tự tắt sau 10 phút hoặc zeroterm đã thoát) và lần bật sau dùng mã mới; bấm Alt+Q rồi quét lại |
| Chữ Trung, Nhật, Hàn hiện thành ô vuông | thiếu `/usr/share/zeroterm/wide-*.bin`; cài lại gói |
| Icon emoji hiện thành ô vuông | chưa hỗ trợ emoji (ký tự ngoài BMP) |
| Phím Sym ra ký tự sai | zeroterm đọc bảng `/usr/share/keymaps/tca8418_keypad_m5stack_keymap.map`; kiểm tra file này còn nguyên |
| Màn hình đứng sau khi zeroterm thoát bất thường | launcher sẽ vẽ lại khi quay về; nếu không: `systemctl --user restart APPLaunch` |

---

## Bảo mật

- Web server **chỉ chạy khi bạn bấm Alt+Q** và tự tắt sau 10 phút không dùng.
- Mỗi lần zeroterm khởi động tạo một **mã truy cập ngẫu nhiên** (8 ký tự). Mọi request không có mã đều bị từ chối (403).
- Kết nối là **HTTP không mã hoá**. Trên mạng Wi-Fi tin cậy (nhà, văn phòng) thì không sao; **không nên** bật web clipboard trên Wi-Fi công cộng hoặc khi clipboard chứa mật khẩu quan trọng.
- Trang web có thể **gõ vào terminal**: ai có link là có thể chạy lệnh dưới quyền user của bạn. Đừng chia sẻ link hay mã QR, và tắt server (Alt+Q rồi X) khi dùng xong.
- Lịch sử clipboard lưu dưới dạng văn bản thường trong `~/.local/share/zeroterm/clip` (quyền `0700`).
- Chương trình trong terminal **không đọc được** clipboard qua OSC 52 (chỉ ghi được), để tránh lộ dữ liệu.


---

## Tài liệu tham khảo

- [Tài liệu CardputerZero (cardputer.cc)](https://cardputer.cc/#/documents)
- [Tài liệu M5Stack CardputerZero](https://docs.m5stack.com/en/CardputerZero)
- [CardputerZero/Template](https://github.com/CardputerZero/Template): template app chính thức
- [m5stack-cardputer-zero-app-guide](https://github.com/Prophet60191/m5stack-cardputer-zero-app-guide): hướng dẫn viết app
- [m5stack-cardputer-zero-app-shell](https://github.com/Prophet60191/m5stack-cardputer-zero-app-shell): ví dụ app shell
