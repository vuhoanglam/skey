# Cài đặt và nâng cấp SKey 0.6.3

Các lệnh bên dưới tạo gói thử nghiệm trong `build/packages/`, không chạy trình cài đặt. [CI](../.github/workflows/ci.yml) đính kèm gói thử nghiệm vào lần chạy thành công, không ký phát hành và không công bố GitHub Release.

[Quy trình phát hành](../.github/workflows/release.yml) chỉ chạy khi đẩy thẻ mới dạng `vX.Y.Z` khớp với phiên bản trong cả `CMakeLists.txt` và `platform/macos/Info.plist`. Cần bảo vệ thẻ phát hành khỏi sửa và xóa bằng quy tắc của kho. Khi cả hai nền tảng đều thành công, quy trình công bố hai bộ cài và `SHA256SUMS.txt` trên GitHub Releases.

## Windows x64

**Bản Windows hiện chưa ký số.** Kế hoạch ký qua [SignPath.io](https://signpath.io/) đang chờ [SignPath Foundation](https://signpath.org/) phê duyệt. Ghi chú phát hành nêu rõ tình trạng chưa ký. Sau khi được duyệt và bật `SIGNPATH_ENABLED=true`, quy trình sẽ ký và kiểm tra `SKey.exe`, `skey_tsf.dll` và `skey_path.exe` trước khi đóng gói, rồi ký và kiểm tra bộ cài. Nếu ký hoặc kiểm tra thất bại, quy trình dừng.

Dùng Visual Studio, CMake và NSIS **3.11 trở lên**. Từ thư mục gốc, chạy trong PowerShell.

```powershell
cmake -S . -B build/native -A x64
cmake --build build/native --config Release
ctest --test-dir build/native -C Release --output-on-failure
./packaging/windows.ps1
```

Chuyển sang bàn phím khác, thoát SKey từ khay và đóng các ứng dụng đang dùng bộ gõ. Nếu từng đăng ký DLL thủ công ở thư mục khác, [hủy đăng ký DLL cũ](../platform/windows/README.md) trước. Trình cài đặt yêu cầu quyền quản trị và hiển thị tiến trình trong một cửa sổ nhỏ của SKey. Cửa sổ tự đóng khi cài xong. Khi cập nhật, SKey hiển thị tiến trình tải, chờ bạn cấp quyền rồi chạy bộ cài với `/S`. Cả hai cách đều không hiện các trang của NSIS. Nếu hỏng giữa chừng, bản cũ được trả lại và mở lại. Lần đầu, chọn **Đổi…** nếu muốn đặt thư mục SKey ở nơi khác rồi bấm **Cài đặt**. Mặc định là `C:\Program Files\SKey`. Cập nhật giữ nguyên chỗ đã cài. Trình cài đặt thêm lối tắt Start và mục gỡ cài đặt. Nếu dùng TSF, sau lần cài đầu hãy đăng nhập lại rồi thêm SKey vào bàn phím tiếng Việt. Khi cập nhật có thể cần khởi động lại để các ứng dụng nạp DLL mới.

Chỉ chọn ổ NTFS cố định trên máy. SKey tạo thư mục riêng với quyền ghi dành cho quản trị viên và hệ thống. Không chọn liên kết, thư mục do người dùng thường quản lý hoặc thư mục SKey chứa dữ liệu riêng. Để cài tự động, dùng `/S`; nếu cần, thêm `/D=D:\SKey` cuối dòng lệnh, không đặt trong dấu nháy ngay cả khi đường dẫn có khoảng trắng. Tham số này chỉ áp dụng lần đầu và chịu cùng kiểm tra quyền.

**Chọn một chế độ nhập** trong `SKey.exe`:

- **TSF Native IME** dùng `skey_tsf.dll` đã đăng ký và bàn phím SKey của Windows. Bản x64 không cung cấp DLL TSF 32-bit. Thử trong ứng dụng cho phép nạp DLL phát triển.
- **Universal Hook Mode** hoạt động ngay khi chọn Hook và chạy `SKey.exe`, không cần đăng ký TSF hay ký mã. Dùng bàn phím nền không có bộ gõ khác. Có thể dùng với ứng dụng desktop, 32-bit và Store nhận `SendInput`. Quyền tiến trình và chính sách ứng dụng vẫn có thể chặn thao tác. Thoát SKey để dừng Hook. Chọn lại TSF để dùng dịch vụ native.

**Hook nhận cả phím gõ trong ô mật khẩu**, chỉ xử lý trong bộ nhớ, không ghi nhật ký hay lưu nội dung. TSF bỏ qua ô được ứng dụng đánh dấu là mật khẩu hoặc riêng tư, nhưng không phải ứng dụng nào cũng đánh dấu. Thoát SKey để dừng Hook trước khi nhập thông tin nhạy cảm.

Hai chế độ không xử lý phím đồng thời. Việc Hook không cần chữ ký không thay đổi yêu cầu quyền quản trị của trình cài đặt.

## macOS 13 trở lên

Cần Xcode 26 trở lên (bản đầy đủ có `actool`) để biên dịch biểu tượng ứng dụng.

```sh
bash platform/macos/build.sh
bash packaging/macos.sh
```

Gói `SKey-<phiên bản>-macOS-universal.pkg` chứa một ứng dụng `/Applications/SKey.app` (arm64 và x86_64). Khi cài thủ công, thoát SKey trước khi mở gói. Sau khi cài trên ổ khởi động, `postinstall` chuyển quyền sở hữu riêng cây `SKey.app` cho tài khoản quản trị đang đăng nhập để lần sau ứng dụng tự cập nhật. Bỏ qua nếu không xác định được tài khoản, là root hoặc không thuộc nhóm admin. Không đổi quyền thư mục `/Applications` hay tùy chọn người dùng. Mở SKey, dùng bàn phím ABC và cấp quyền Accessibility từ biểu tượng thanh menu. Ứng dụng phát triển được ký ad hoc.

Bản phát hành macOS được ký bằng **Developer ID Application** và **Developer ID Installer**, được Apple công chứng và đính kèm vé công chứng. Quy trình dừng nếu thiếu bất kỳ bí mật nào: `APPLE_CERT_P12`, `APPLE_CERT_PASSWORD`, `APPLE_SIGN_APP_IDENTITY`, `APPLE_SIGN_INSTALLER_IDENTITY`, `APPLE_NOTARY_APPLE_ID`, `APPLE_NOTARY_TEAM_ID`, `APPLE_NOTARY_PASSWORD`.

## Kiểm tra phiên bản

Trên macOS, chọn **Kiểm tra cập nhật…** trên thanh menu. Trên Windows, chọn mục cập nhật trong menu **…**. Ứng dụng kiểm tra bản phát hành ổn định công khai của [vuhoanglam/skey](https://github.com/vuhoanglam/skey/releases). Mặc định SKey kiểm tra khi mở máy và mỗi 3 giờ, lỗi thì thử lại sau 15 phút; tắt **Tự động kiểm tra cập nhật** trong cài đặt nếu muốn. Bấm **Cập nhật** để tải và xác thực bộ cài. Nếu thiếu bộ cài hoặc SHA256SUMS.txt, dùng trang Releases. Chỉ push lên main chưa tạo phiên bản trong Releases.

Trên macOS, SKey kiểm tra SHA-256, chữ ký Developer ID Installer và Gatekeeper, rồi giải nén gói mà không chạy tập lệnh. Sau khi kiểm tra chữ ký Developer ID Application, Team ID, mã ứng dụng và phiên bản, SKey đổi chỗ hai ứng dụng bằng một thao tác nguyên tử và mở lại trên thanh menu. Nếu bản mới không khởi động được, SKey đổi lại và bản cũ tiếp tục chạy. Khi không ghi được ứng dụng hoặc thư mục chứa nó (chẳng hạn bản cũ thuộc root hoặc tài khoản thường), SKey mở gói đã xác thực bằng Trình cài đặt macOS. Lần nâng cấp từ 0.6.1 vẫn cần đi qua trình cài đặt.
