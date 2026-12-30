# Kiểm tra SKey

## Phạm vi kiểm tra hiện tại

[CI](../.github/workflows/ci.yml) chạy CTest trên Linux, Windows và macOS. Ba nhóm C kiểm tra bất biến, tùy chọn và chính sách ứng dụng; sáu nhóm Python kiểm tra corpus, tùy chọn, gói phát hành, DFA biên dịch và hai bảng sinh sẵn. Khi thiếu Python 3, CMake cảnh báo và bỏ qua sáu nhóm này. Linux còn chạy sanitizer, libFuzzer và các bài Node.js trên WebAssembly, trình soạn thảo và trang cài đặt với DOM mô phỏng.

| Ranh giới | Điều được kiểm tra | Phần còn lại |
|---|---|---|
| CBMC | Phép sửa đuôi; một bước phiên hoặc tùy chọn với bộ ghép, DFA và phép sửa được mô hình hóa; hai DFA thật; vị trí dấu trên cặp nguyên âm. `sk_step_rules` phải giữ nguyên từng byte đầu ra khi từ chối phím hoặc cờ. | Không suy ra mọi chuỗi gõ đều đúng tiếng Việt. |
| Bộ ghép C | Quét nhân âm và âm cuối tới 8 phần tử kể cả phím mới; kiểm tra cặp uơ/ươ, chuyển dấu qu/gi, xoong và coóc. Bước đầy đủ xét mọi phím trên vùng hiển thị 0–1 ký tự bất kỳ và các tiền tố 2–7 ký tự của **nghiêng**. | Không vét cạn mọi tổ hợp đầu vào dài 2–7. Xem [miền kiểm chứng](../verify/README.md). |
| Chính sách C | `sk_host_step` bỏ cả hai lịch sử khi mất đồng bộ trước ghi, xử lý lại phím một lần, giữ cấu hình và tách tiền tố đã chốt khỏi từ đang ghép. CBMC giả định bước từ thành công; CTest phát lại bằng lõi thật. `SK_ESCAPE` khôi phục một lần rồi chuyển tiếp khi đã khóa hoặc ở `SK_PLAIN` / `SK_RESTORED` trùng phím gốc. | Việc phát hiện sai vị trí và quyết định có thể ghi thuộc về ứng dụng. Không phát lại sau khi đã ghi. |
| Lean và WP | Lean chứng minh dựng lại đích, tính tối thiểu của sửa đuôi và đồng bộ trên danh sách; nhận dạng và tính sống của cây tiền tố, với giả thiết biểu diễn cho bảng. WP xét hợp đồng ACSL của `sk_make_edit` trên x86-64. | Lean không kiểm tra mã C, trình sinh Python hoặc nội dung bảng cụ thể. |
| Windows | CTest nạp DLL kiểm tra ABI và chạy thử `SKey.exe`. COM mô phỏng (`windows_tsf_mock_*`) kiểm tra vòng đời `ITfComposition`, vùng chọn, đổi con trỏ, mất quyền ghi, gọi lồng và Escape. Kiểm thử Hook (`windows_hook_engine_*`) xét sự kiện tự chèn, Unicode, đổi focus và phím phối hợp. | Không chứng minh đăng ký TSF thành công trên máy người dùng, thời điểm gọi lại của ứng dụng thực hay kết quả `SendInput`. |
| macOS | `Smoke.swift` chạy `HookEngine` với lõi C và mô phỏng chuỗi sự kiện đến ứng dụng: Telex, VNI, Backspace, UTF-16, gợi ý, Terminal, gõ tắt, phím tắt, mất đồng bộ, tùy chọn và kiểm tra SHA-256. Smoke còn kiểm tra các điều khiển gốc của bảng điều khiển ngoài màn hình. CI kiểm tra nội dung gói và đối chiếu tập lệnh duy nhất `postinstall` với mã nguồn. | Không kiểm tra quyền Accessibility, bố cục trên màn hình thật hay việc ứng dụng đích nhận đủ sự kiện. |

Trên máy Mac có chứng chỉ Developer ID Application của SKey, đặt `APPLE_SIGN_APP_IDENTITY` rồi chạy `python3 tests/macos_update.py`. Hai ứng dụng AppKit tạm dùng mã cập nhật thật sau bước xác thực gói. Phép thử kiểm tra PID, phiên bản, cửa sổ, designated requirement, dọn bản cũ, từ chối sai phiên bản/mã ứng dụng, thiếu Team ID hoặc chữ ký hỏng, chọn Installer khi thư mục chỉ đọc và hoàn tác nếu bản mới thoát trước khi báo sẵn sàng. Không chạy Installer hay bật bộ gõ.

### Cần thử trên máy thật trước khi phát hành

1. Windows 10/11: cài, nâng cấp và gỡ gói. Chọn **TSF Native IME**, kiểm tra `skey_tsf.dll`, `ITfTextInputProcessorEx` và các nhóm tính năng TSF. Chuyển sang **Universal Hook Mode** (`WH_KEYBOARD_LL` + `SendInput`), kiểm tra không xử lý kép, kể cả khi đổi ứng dụng và thoát `SKey.exe`. Thử ứng dụng desktop 64/32-bit, Store và cửa sổ khác mức quyền.
2. macOS: cài gói, mở `/Applications/SKey.app`, dùng ABC.
   - Cài bằng tài khoản quản trị, kiểm tra chủ sở hữu của riêng cây `SKey.app`. Giữa hai bản phát hành hỗ trợ tự cập nhật, so sánh `codesign -dr - /Applications/SKey.app` trước/sau. Bấm **Cập nhật**: không hiện Installer, không hỏi mật khẩu; bản mới chạy đúng một biểu tượng, không mở cửa sổ, giữ quyền Accessibility và gõ `tieengs` → `tiếng` đúng một lần. Kiểm tra cả khởi động khi đăng nhập. Với bản thuộc root hoặc tài khoản thường không ghi được, kiểm tra SKey mở gói đã xác thực bằng Installer.
   - Khi cập nhật, so sánh tiến độ với số byte thực tải. Nếu không biết dung lượng, không hiện phần trăm. Ngắt mạng, kiểm tra **Đóng** (Esc), **Thử lại** (Return) cùng VoiceOver, Giảm chuyển động và hai giao diện sáng/tối.
   - Mở **Bảng điều khiển…**. Kiểm tra thứ tự **Bảng điều khiển**, **Gõ tắt**, **Ứng dụng**, **Gõ thử**, **Giới thiệu**. Trang đầu phải hiện đủ các tùy chọn mà không cần cuộn ở kích thước mặc định. Dùng `⌘,` hoặc mở lại SKey để quay về trang đầu.
   - Chuyển kiểu gõ bằng một lần bấm, kiểm tra ví dụ khi rê chuột và thử ghi cùng một phím tắt hai lần. Khi tắt khôi phục từ tiếng Anh, **Cho phép F, J, W, Z** chỉ hiện với Telex đầy đủ. Kiểm tra giao diện sáng, tối, theo hệ thống và Giảm độ trong suốt, kể cả khi dùng bàn phím và VoiceOver.
   - Bấm vào phím khôi phục, nhấn Delete để tắt rồi ghi lại Esc. Thử thêm, sửa và xóa từ gõ tắt và quy tắc ứng dụng; kiểm tra **Ứng dụng vừa dùng**. Chỉ danh sách và ô nhập dài được cuộn.
   - Đặt phím chuyển là Control + Shift. Giữ Control, bấm và nhả Shift ba lần: đổi ngôn ngữ ba lần ngay khi nhả Shift. Bấm thêm Space trong tổ hợp thì không đổi.
   - Trong **Gõ tắt**, tạo `vn` → `Việt Nam` và bật gõ tắt. Gõ `tieengs vn ` bằng Telex trong **Thay bằng**: được `tiếng vn `, lưu và mở lại. **Viết tắt** vẫn nhận `tieengs` nguyên dạng.
   - Khi thanh địa chỉ hiển thị `an[y.com]` với đuôi được chọn, nhấn Backspace rồi gõ `s`: được `án` nếu Accessibility đọc được vùng chọn.
   - Trước và sau khi cấp quyền, dùng **Gõ thử** với Telex (`tieengs`) và VNI (`tie61ng`). Cả hai phải cho đúng một chữ `tiếng`. Thử Backspace, chọn và thay thế văn bản, xóa nội dung và kiểm tra cột đang dùng.
   - Khi chưa có quyền, bấm **Cấp quyền Accessibility…** từ thanh menu. Kiểm tra đúng danh sách quyền trong Cài đặt hệ thống, kéo biểu tượng từ hướng dẫn vào danh sách và xác nhận Cài đặt hệ thống vẫn giữ tiêu điểm.
   - Di chuyển cửa sổ Cài đặt hệ thống sang hai mép màn hình và thử trên màn hình hẹp. Mũi tên phải đi từ biểu tượng đến danh sách, đứng yên khi bật Giảm chuyển động và biến mất ngay khi kéo. Thử bấm vào danh sách xuyên qua mũi tên. Đóng hoặc che cửa sổ Cài đặt hệ thống: không còn mũi tên trên ứng dụng khác. Sau khi đóng hướng dẫn, kiểm tra CPU khi chờ cấp quyền.
   - Từ chối cấp quyền, đóng hướng dẫn, chuyển sang trang khác trong Cài đặt hệ thống rồi bấm lại ở đầu **Bảng điều khiển** của SKey. Kiểm tra đúng trang và chỉ một cửa sổ hướng dẫn ở cả giao diện sáng và tối. Nếu SKey đã có trong danh sách, bật công tắc mà không kéo lại. Xác nhận hướng dẫn tự đóng và gõ được `tieengs` → `tiếng` bằng Telex mà không mở lại SKey.
   - Kiểm tra biểu tượng V/E khi đổi ứng dụng, khởi động cùng hệ thống và phím tắt chỉ có phím bổ trợ. Thử thanh địa chỉ Chrome/Safari có gợi ý, VS Code, Spotlight và Terminal. Kiểm tra dấu phân cách không lặp, không còn ký tự đệm, không gạch chân.
3. Trên cả hai nền tảng: thử thay vùng chọn cạnh emoji, di chuyển con trỏ giữa từ, đổi ô nhập, từ chối ghi, hoàn tác, Backspace và hai lần Escape. Thử trường bảo mật với dữ liệu giả. Xác nhận gõ tắt không sửa nhầm tiền tố cũ.

## Số liệu lịch sử

Xem [số đo 0.5.0 và đối chứng 0.4.0](evidence/v0.5.0/README.md). Số liệu và nhật ký dưới đây thuộc các lần chạy cũ, không xác nhận các bước CI mới.

## SKey 0.2.0 và XKey 1.2.33

Ngày 26/12/2026, hai lõi được chạy trên cùng máy Linux x86-64. SKey đạt **7.913/8.046** so với **6.720/8.046** cho XKey. Khi phát lại toàn bộ tập phím, trung vị của SKey là **71,35 ns/phím**, so với **2.956,98 ns/phím** ở cấu hình XKey nhanh nhất trong các cấu hình đã thử. Đây là số đo của hai cách triển khai trong môi trường này. Không suy ra tốc độ hiển thị chữ trong ứng dụng.

## 1. Kết quả trên tập gốc

Dùng toàn bộ [CSV Telex](https://github.com/xmannv/xkey/blob/ee58205e94e55cc68cd9e14d15aa367b679482d2/XKeyTests/Resources/telex_test_suite.csv) của XKey tại `ee58205`. Mỗi dòng có một khoảng trắng để chốt ở cuối. Điểm chấp nhận các biến thể mà chính dòng đó liệt kê. Dấu câu và ranh giới từ đi qua từng lõi. SKey được chấm bằng cách áp dụng phép xóa và chèn lên một bộ đệm độc lập rồi so với trạng thái mong đợi sau từng sự kiện.

| Nhóm | Ca | SKey 0.1 | XKey | SKey 0.2 |
|---|---:|---:|---:|---:|
| Chuyển dấu | 401 | 396 | 400 | **401** |
| Khôi phục nguyên văn | 7.217 | 624 | 5.895 | **7.084** |
| Giữ nguyên chữ | 362 | 354 | 359 | **362** |
| Hủy dấu bằng phím lặp | 66 | 66 | 66 | 66 |
| Tổng | 8.046 | 1.440 | 6.720 | **7.913** |
| Tỷ lệ | | 17,90% | 83,52% | **98,35%** |

Kết quả XKey khớp cả bốn nhóm với dữ liệu thử nghiệm của [CI macOS](https://github.com/xmannv/xkey/actions/runs/51674904861) tại đúng commit này. So sánh từng dòng cho thấy 6.718 ca cả hai đúng, 1.195 ca chỉ SKey đúng, 2 ca chỉ XKey đúng và 131 ca cả hai sai. Hai ca chỉ XKey đúng là `therefore` và `ports`. SKey lần lượt cho `thẻoe` và `pót`. Ví dụ ngược lại là `qusy`, SKey cho `quý`, XKey giữ `qusy`.

**Nhóm khôi phục chiếm 89,70% số dòng.** Ba chuỗi `gif`, `aaa` và `ww` có các dòng yêu cầu đáp án trái nhau. Không loại dòng khó, dòng trùng hay dòng mâu thuẫn. Chênh lệch ròng là 1.193 ca, tương đương 14,83 điểm phần trăm. Số lỗi giảm từ 1.326 xuống 133. Đây là bộ hồi quy đã được xem khi phát triển. Hệ thống không đọc câu trả lời từ CSV, cũng không nhúng danh sách từ vào lõi. Không dùng tỷ lệ này để suy ra xác suất đúng trên văn bản tự nhiên.

## 2. Chi phí tính theo mỗi phím

Ba lần khởi chạy tiến trình, mỗi lần năm lượt cho từng cấu hình, đổi thứ tự luân phiên. Tất cả ghim vào CPU logic 4 của Xeon Platinum 8573C trên máy dùng chung. Swift 6.1.2 chạy `-O -whole-module-optimization`, Clang 17 chạy `-O3 -DNDEBUG`. Số liệu bên dưới là trung vị, nhỏ nhất và lớn nhất của 15 **trung bình theo lô**, tính bằng ns/phím. Không đo p99 phím đơn lẻ.

| Khối lượng công việc | Trung vị | Min | Max |
|---|---:|---:|---:|
| 66.282 phím, SKey | **71,35** | 46,02 | 185,60 |
| 66.282 phím, XKey với sự kiện chuẩn bị sẵn và luôn cho qua kiểm tra chính tả | 2.956,98 | 2.810,63 | 3.549,08 |
| 66.282 phím, XKey tự ánh xạ sự kiện và luôn cho qua kiểm tra chính tả | 5.337,36 | 5.107,43 | 6.600,34 |
| 66.282 phím, XKey với sự kiện chuẩn bị sẵn, chính tả như khi chấm | 7.177,12 | 6.882,14 | 9.068,16 |
| `truowngf ` lặp 20.000 phím, SKey | **82,40** | 47,46 | 234,19 |
| `truowngf ` lặp 20.000 phím, XKey theo cấu hình kiểm thử tốc độ | 4.941,28 | 4.312,64 | 10.786,94 |

Tỷ số 41,44 lần lấy hai trung vị của toàn corpus và so với cấu hình XKey có chi phí thấp nhất. Cấu hình này đưa ánh xạ phím và phân loại ký tự ra ngoài vòng đo, đồng thời dùng `spellCheckVerdictOverride` giống [phép thử tốc độ của XKey](https://github.com/xmannv/xkey/blob/ee58205e94e55cc68cd9e14d15aa367b679482d2/XKeyTests/KeystrokePerfTests.swift). Độ chính xác được chấm riêng với thiết lập mặc định. XKey nhận Swift Character, SKey nhận giá trị phím đã chuẩn bị. Chênh lệch còn bao gồm Foundation, quản lý bộ nhớ và khối lượng công việc từng lõi. Không quy chênh lệch cho riêng C hay Swift.

Mỗi tiến trình liên kết cả hai lõi. Không chạy AppleSpell, cài AppKit, nạp từ điển hay gọi ứng dụng chỉnh sửa. Bộ điều hợp Linux thay các dịch vụ macOS bên ngoài như App Group và vô hiệu hóa hàm gỡ lỗi Accessibility. Danh sách thay đổi và cấu hình chính xác có trong [hướng dẫn A/B](../bench/compare/README.md). Không công bố số đo này như thời gian native của XKey trên Mac.

## 3. Kiểm tra riêng với chữ tiếng Việt

Dùng [vi-DauCu.dic](https://github.com/xmannv/hunspell-vi/blob/main/dictionaries/vi-DauCu.dic) của hunspell-vi. Chọn 5.962 mục duy nhất, chữ thường, chứa ký tự ngoài ASCII, chỉ có chữ cái và mã hóa được bằng [quy tắc tạo phím](../bench/vietnamese.py). Hai bên nhận cùng một cách gõ cho từng mục, thêm dấu thanh sau cùng. Không nạp từ điển vào hai lõi.

| Cách chấm | XKey | SKey |
|---|---:|---:|
| Telex, khớp chính xác dấu cũ | 5.876 | 5.952 |
| VNI, khớp chính xác dấu cũ | 5.886 | 5.959 |
| Telex, chấp nhận cả hai vị trí dấu | **5.946** | **5.952** |
| VNI, chấp nhận cả hai vị trí dấu | **5.956** | **5.959** |

Mỗi phương thức có 70 ca XKey chỉ khác vị trí cùng một dấu thanh trong cặp mở oa, oe, uy. Khi chấp nhận cả hai kiểu, lợi thế thực tế ở tập này còn **6 ca Telex, 3 ca VNI**. Tập bổ sung cũng được dùng để phát hiện lỗi và sửa quy tắc trong quá trình phát triển. Đây không phải đánh giá mù. Bảy chuỗi Telex có hai đáp án do bộ sinh phím đơn giản dùng `oo` cho cả ô và hai chữ o. Có thể gõ `cooocs` để nhận `coóc`. Từ mượn và những chuỗi như `têt`, `palăng` còn hạn chế.

## 4. Chạy lại và kiểm tra độc lập

Cần Python 3.10+, bộ công cụ Swift 6.1.2 có Clang trên Linux, bản XKey đúng commit và bản C đã build theo README. Chọn CPU nằm trong tập CPU được cấp. Thư mục đầu ra phải mới. Nếu chỉ cần tập chính có thể bỏ `--dictionary` hoặc `--baseline`. Các chỉ số kiểm tra hàm băm nằm trong JSON.

```sh
python3 bench/collect.py --xkey ../xkey --cpu 4 --out build/results \
  --dictionary ../vi-DauCu.dic --baseline ../skey-0.1
python3 bench/audit.py build/results ../xkey
```

- [Số đo thô của 90 lô](evidence/raw.csv) và [thống kê A/B](evidence/telex.json).
- [SKey 0.1](evidence/baseline.json), [đối chiếu theo cặp](evidence/paired.json), [Telex bổ sung](evidence/dictionary-telex.json) và [VNI bổ sung](evidence/dictionary-vni.json).
- [CBMC sửa đuôi](evidence/cbmc.log), [CBMC phiên](evidence/session.log), [CBMC âm tiết](evidence/phonology.log), [Lean](evidence/lean.log) và [WP ngoại tuyến](evidence/wp-offline.log). Xem [phạm vi cụ thể](../verify/README.md).

## 5. Kiểm thử của bản 0.2.0

- Release GCC 14 và Clang 19 ASan/UBSan đều đạt 5/5 nhóm CTest. Có 223 ca Telex, 200 ca VNI và một triệu bước mô phỏng trên mỗi bản. libFuzzer chạy 200.000 lượt, seed 3917, tối đa 128 byte. LeakSanitizer bị tắt do môi trường giới hạn.
- WebAssembly trùng kết quả CLI ở 100.000 phím ngẫu nhiên cùng các ca chốt từ, khôi phục và thay vùng chọn. Mô phỏng thao tác ô nhập bằng Node.js.
- MinGW đã tạo hai DLL x64. Bài thử C++ về sự kiện TSF và bài thử Swift về phiên nhập đều chạy trên Linux. Ở lần đo đó chưa chạy COM trên Windows, liên kết AppKit trên Mac hay thử trong ứng dụng thực. Lúc đó chưa chạy GitHub Actions. Cần xác nhận hành vi khi chọn chữ, đổi focus, từ chối ghi, hoàn tác và nhập vào trường nhạy cảm trước khi phát hành.
