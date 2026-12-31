# Phạm vi kiểm chứng của SKey 0.5

Từ thư mục gốc, chạy `./verify/check.sh all` để kiểm tra lần lượt phép sửa, phiên gõ, tùy chọn, chính sách ứng dụng, hai DFA, bộ ghép dấu, mô hình Lean và hợp đồng ACSL qua WP ngoại tuyến. CBMC cần bộ tiền xử lý C. Các phiên bản đã dùng là CBMC 6.11.0, Lean 4.19.0, Frama-C 25 Manganese, Why3 1.5.1 và Z3 4.8.12. Xem cách cài trong [CI](../.github/workflows/ci.yml).

| Lệnh | Điều kiện đã kiểm tra |
|---|---|
| `./verify/check.sh cbmc` | Hàm C `sk_make_edit` nhận hai mảng 32 bit độc lập có độ dài tùy ý từ 0 đến 32. Sau phép sửa, độ dài và từng phần tử phải khớp đích. Tiền tố chung giữ lại phải dài nhất. |
| `./verify/check.sh session` | Một lần gọi hàm C `sk_step` từ mọi trạng thái hợp lệ với một phím 32 bit bất kỳ, theo các hợp đồng bên dưới. |
| `./verify/check.sh rules` | [Mô hình tùy chọn](rules_cbmc.c) gọi `sk_step_rules` với mặt nạ 8 bit và phím 32 bit tùy ý từ mọi trạng thái hợp lệ. Kiểm tra từng byte đầu ra khi từ chối phím hoặc tổ hợp cờ, giới hạn khi bỏ phụ âm đầu F/J/W/Z, Unicode, chính sách khôi phục, Escape và Backspace. Khi tắt cả kiểm tra lẫn khôi phục, mọi phím không bị `SK_STRICT` hay `w` đầu từ giữ lại đều phải hỏi `sk_tone_is_letter`; nếu câu trả lời là có, phím được thêm nguyên văn và từ bị khóa. Phím dấu lặp lại ngay sau đó không thêm chữ. Ở các cấu hình khác không được hỏi. Kiểm tra đường đi của `SK_STRICT` sau âm cuối, `w` đầu từ và cách giữ hay bỏ phím tắt ư ở `SK_SIMPLE1` / `SK_SIMPLE2`. Mô hình giả định hợp đồng hàm ghép chữ, DFA và phép sửa. Không chứng minh tính đúng chính tả hay hành vi ứng dụng. |
| `./verify/check.sh policy` | [Chính sách ứng dụng](policy_cbmc.c): một lần gọi `sk_host_step`, giữ phương thức, kiểu dấu, phím và cờ khi mất đồng bộ, bỏ lịch sử cũ, kiểm tra giới hạn, NUL cuối khóa, điều kiện tra và nội dung tiền tố đã chốt. |
| `./verify/check.sh compose` | Các điểm vào riêng cho `find_nucleus`, `modify_shape` và `sk_compose` đến giới hạn DFA; xem miền đầu vào bên dưới. |
| `./verify/check.sh tones` | Với hai nguyên âm đã xác định, kiểm tra hàm chọn vị trí và hàm đặt dấu của mã C trên mọi cặp trong bảng 144 ký tự, sáu thanh, cả hai kiểu đặt dấu, có hoặc không có phụ âm cuối. Kiểm tra cả việc giữ nguyên hoa thường, dạng nguyên âm và phụ âm cuối. |
| `./verify/check.sh phonology` | Hai hàm C đọc bảng thật, với dãy 0 đến 32 phần tử 32 bit tùy ý. Tất cả đích chuyển đều hợp lệ, trạng thái chết tự lặp và mọi từ được phép chốt đều vượt qua phép xét tiền tố. Có thêm kiểm tra sáu thanh trên các âm cuối c và ch trong mẫu ba + âm cuối. |
| `./verify/check.sh lean` | Các định lý trên danh sách và cây tiền tố trong [Edit.lean](Edit.lean) và [Trie.lean](Trie.lean). |
| `./verify/check.sh wp-offline` | Hợp đồng ACSL, bất biến vòng lặp, đại lượng giảm và điều kiện an toàn của `src/edit.c` trên mô hình x86-64. |

Ngoại trừ `compose`, các lệnh CBMC dùng giới hạn mở vòng lặp 33 và bật `--unwinding-assertions`. Tăng dung lượng cần cập nhật cả giới hạn này. Mỗi nghĩa vụ được kiểm tra dưới các điều kiện đầu vào cụ thể trong tệp tương ứng. Số nghĩa vụ không phải lượng ca thử độc lập.

## Hợp đồng của bước gõ

[session_cbmc.c](session_cbmc.c) kiểm tra lựa chọn một trong bốn hành động, giới hạn bộ đệm, trạng thái kế tiếp, xử lý phím không hợp lệ, thêm lịch sử, Backspace, Escape, chuyển sang gõ nguyên văn, khôi phục tại ranh giới từ và bỏ qua phần còn lại khi tràn. Hai quyết định âm tiết là hai giá trị Boolean tùy ý. Kiểm tra bao gồm cả trường hợp ứng viên qua được phép xét tiền tố nhưng bị từ chối khi chốt.

- Hàm ghép chữ được giả định giữ nguyên kiểu gõ, lựa chọn vị trí dấu và lịch sử đã thêm phím, trả một chuỗi Unicode hợp lệ không rỗng, không ngắn đi và không dài hơn lịch sử, cùng cờ đang ghép hoặc vừa hủy.
- Hàm tính phép sửa được giả định trả về số lượng xóa và chèn hợp lệ, hai số cùng bằng 0 khi và chỉ khi hai chuỗi bằng nhau. Địa chỉ, độ dài và đích sửa thực tế được kiểm tra. Nội dung phép sửa được chứng minh riêng cho mã C bằng CBMC và WP.
- Hàm viết từ hỏng thành chữ (`sk_spelt`) được giả định trả một chuỗi Unicode bất kỳ, dài từ 1 đến số phím cần viết. Mô hình kiểm tra hàm chỉ được hỏi một lần, đúng lúc từ hỏng, đúng từ và đúng lịch sử; kết quả phải đến nguyên vẹn phép sửa hoặc trạng thái mới. Escape không hỏi hàm này và luôn trả đủ phím. Nội dung chuỗi do `check_spelt` kiểm tra.

Escape trong phiên trống phải trả `SK_PASS`; khi đã khóa nguyên văn hoặc đang ở `SK_PLAIN` / `SK_RESTORED` và văn bản khớp lịch sử, phải trả `SK_COMMIT` không sửa. Trường hợp còn lại của từ đang gõ phải phục hồi và khóa bằng `SK_EDIT`.

Ở `SK_RESTORED`, Backspace bỏ phím thô cuối rồi dựng lại từ. Mô hình coi hàm ghép chữ và DFA là hai hàm tất định bất kỳ, cho bởi bảng từ tạo thành sau từng phím thô. Mỗi bước dựng lại phải nhận đúng từ ở hàng trước và phím thô kế tiếp. Kết quả phải là đúng hàng cuối ở trạng thái đang ghép, hoặc `SK_RESTORED` nếu có phím bị hủy hay bị DFA từ chối: đúng chuỗi `sk_spelt` viết ra cho các phím thô còn lại, với từ hỏng ở phím đầu tiên như vậy.

Khi một phím làm từ bị khôi phục, trạng thái mới là `SK_RESTORED` khi và chỉ khi lịch sử trước phím đó dựng lại đúng từ đang hiển thị; nếu không, phải là `SK_PLAIN`. Hai điều này cùng cho thấy Backspace ngay sau đó trả lại đúng từ cũ. Bước ghép hai điều kiện không nằm trong mô hình; [`replay.h`](../tests/replay.h) kiểm tra trực tiếp trên mã thật.

`rules` chạy thêm mô hình phiên với `SKEY_CUSTOM_RULES`: cùng `transition.h`, mọi mặt nạ hợp lệ và một hàm bọc bất kỳ, kiểm tra cả việc truyền đúng mặt nạ ở từng bước dựng lại. Hàm bọc thật được kiểm tra riêng khi gõ một phím từ mọi trạng thái đang ghép. `session` và `rules` tách ba điểm vào `composing`, `literal` và `backspace`; hợp lại chúng bao phủ mọi trạng thái và phím.

`policy` chạy mã C của `track` và `sk_host_step`, giả định khởi tạo và bước từ thành công. Mô hình kiểm tra số lần gọi, đối số và ảnh hưởng của hành động lên lịch sử gõ tắt. Khi chốt từ hỏng, tiền tố phải là đúng chuỗi `sk_spelt` viết ra cho từ đó, cùng câu hỏi mà `session` đã kiểm tra. Mô hình không chứng minh kết quả ghép chữ hoặc việc đọc/ghi thực tế của ứng dụng. CBMC 6.11 không xử lý được toán tử điều kiện giữa mảng và 0 trong hai hàm truy cập cho Swift; lệnh chỉ loại hai định nghĩa đó khỏi bản tạm. CTest `policy` gọi thư viện đầy đủ.

## Từ mô hình đến bảng đã biên dịch

Lean chứng minh việc giữ tiền tố chung dài nhất cho phép dựng lại đích, tối thiểu hóa cả số ký tự xóa và chèn. Màn hình vẫn đồng bộ qua mọi dãy hữu hạn nếu trạng thái đầu đồng bộ và ứng dụng thực thi đúng từng phép sửa.

Với ngôn ngữ hữu hạn bất kỳ, mô hình cây tiền tố chấp nhận đúng các từ đã chèn. Một đường đi còn sống khi và chỉ khi có hậu tố đưa đến từ được chấp nhận. Từ đó suy ra tính đúng của bảng nén với giả thiết mỗi cạnh và cờ kết thúc biểu diễn đúng cây. Khi thêm ký tự ở cuối, đường đi đã chết không thể sống lại. Khi dấu sửa ký tự cũ, lõi chạy lại từ gốc. Các định lý khôi phục nguyên văn và bảo toàn tiền tố cần tập chiếu của từ đầy đủ được bao phủ bởi ngôn ngữ xét sớm.

[Kiểm tra bảng đã biên dịch](../tests/automata.py) dựng lại tập hậu tố bằng phép lấy đạo hàm của ngôn ngữ hữu hạn. Chương trình kiểm tra gốc, trạng thái chết, bit chấp nhận, đạt được mọi trạng thái, toàn bộ 2.772 cạnh và ánh xạ Unicode. Đây là kiểm tra hữu hạn viết bằng Python độc lập với bước gộp cây. Chưa có chứng minh trong Lean về trình sinh Python, trình biên dịch C hoặc tính đầy đủ của ngữ pháp tiếng Việt.

## WP với Z3 ngoại tuyến

Trên Debian 12, cài `gcc libc6-dev python3 frama-c-base why3 z3`, chạy `why3 config detect` và `frama-c -wp-detect`. [wp_offline.py](wp_offline.py) dùng cache trống của WP, đối chiếu tên từng mục chưa được Qed giải với đúng một tệp mới do trình điều khiển Z3 xuất ra. Chỉ tiêu đề OCaml được bỏ đi. Z3 đọc nguyên văn công thức SMT-LIB và phải trả đúng `unsat` cho từng mục trong 15 giây. Thay đổi định dạng hoặc thiếu mục sẽ làm bước kiểm tra thất bại. Các cảnh báo trigger của Z3 được ghi riêng.

Quy trình này cho kết quả 18 mục Qed và 24 mục Z3. Có thể gọi `./verify/check.sh wp` để dùng máy chủ Why3 thông thường. Môi trường kiểm thử chặn kết nối socket Unix của máy chủ nên kết quả báo cáo dùng đường ngoại tuyến. Cả hai đường đều sử dụng mục tiêu do WP sinh từ cùng hợp đồng.

## Giới hạn riêng của bộ ghép dấu

[`compose.sh`](compose.sh) gọi CBMC riêng cho từng điểm vào trong [compose_cbmc.c](compose_cbmc.c), dùng trực tiếp `src/compose.c`. Giới hạn mở vòng lặp từ 3 đến 9 có kiểm tra điều kiện thoát. Mức lớn nhất tính cả ký tự vừa thêm và bước thoát sau `SK_LONGEST` (7).

- `check_nucleus`: dãy 0–8 giá trị 32 bit bất kỳ. So với phép quét xuôi dùng chung phân loại nguyên âm, kiểm tra cả điểm bắt đầu/kết thúc, giới hạn ba nguyên âm, loại u/i trong qu/gi và các âm cuối c, m, n, p, t, ch, ng, nh.
- `check_shape`: cặp uo không thanh, có hay không có từng dấu móc, hoa/thường, sau h/b/kh/th/ph, mở hoặc đóng bằng n, với w hoặc 7. Kiểm tra trường hợp một móc, hai móc và hủy.
- `main` và `check_long`: mọi phím Unicode hợp lệ, hai phương thức và hai kiểu dấu, lịch sử cũ tùy ý đã thêm phím, còn chỗ trong vùng hiển thị. Với 0–1 ký tự hiển thị, xét mọi giá trị Unicode hợp lệ. Với 2–7, xét lần lượt các tiền tố của **nghiêng**. Kiểm tra bảo toàn lịch sử và cấu hình, độ dài, mã ký tự, cờ kết quả và thêm dấu sắc sau ng.
- `check_horns`, `check_transfer`, `check_double_o`: các bước cụ thể hoàn chỉnh ươ khi thêm âm cuối hoặc i/u, chuyển cả năm thanh từ qu/gi sang a và duy trì khả năng ghép sau o thứ ba trong `xooong` và `cooocs`.
- `check_late_hat`: chữ a, e, o gõ lại sau n hoặc t (`khongo`, `mataj`), với cả sáu thanh. Mũ chỉ được đặt khi ra âm tiết hợp lệ. Chữ kế tiếp giữ mũ nếu còn ghép được, nếu không thì trả lại các phím đã gõ. Điểm vào này dùng bảng vần thật của `src/phonology.c`.
- `check_foreign`: mũ trễ và thanh theo cả hai thứ tự rồi nhấn lặp phím cuối (`monsoo`, `tomorr`).
- `check_retone`: các vần ao, ua, ia, oa và âm đầu qu sau khi xóa phụ âm cuối, sáu thanh, hai kiểu dấu. Thanh về đúng chỗ của vần mở, các chữ giữ nguyên.
- `check_spelt`: 1–8 phím và chữ hiển thị là giá trị Unicode bất kỳ, từ hỏng ở phím bất kỳ trong đó, ghi tại chỗ hoặc ra mảng khác. So từng ký tự với phép quét xuôi: chỉ bỏ một o khi màn hình có đúng hai o liền nhau từ đúng ba phím o liền nhau, hoặc bỏ mũ của ô do Backspace để lại. Mọi trường hợp khác giữ nguyên các phím.
- `check_tone_letter`: 0–8 ký tự hiển thị, phím và phương thức bất kỳ. So với phép quét xuôi: phím dấu Telex là một chữ khi và chỉ khi hai o liền nhau cuối cùng không mang dấu, từ không kết thúc bằng c hoặc ng ngay sau chúng, vần đang gõ không nằm sau ng đó, và vần đang gõ chưa có thanh.

Đây không phải chứng minh `sk_compose` trên mọi chuỗi Unicode dài 2–7 hoặc mọi phiên 32 phím. Trừ `check_late_hat`, mọi điểm vào nhận câu trả lời tùy ý từ bộ lọc âm tiết, nên kết quả không phụ thuộc vào bảng vần. Kiểm tra giới hạn và tính hợp lệ của Unicode không xác nhận toàn bộ chính tả.
