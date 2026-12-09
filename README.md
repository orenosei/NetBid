# Đấu giá trực tuyến qua TCP

Ứng dụng gồm một server và nhiều client terminal viết bằng C/POSIX. Người dùng có thể tạo phòng, tham gia một phòng tại một thời điểm, đăng bán, đặt giá và mua ngay. Server tự giới thiệu vật phẩm theo thứ tự đăng bán, phát thông báo và chốt giao dịch.

## Biên dịch và chạy

Cần trình biên dịch C, `make` và môi trường POSIX như macOS hoặc Linux. Client dùng ncurses có hỗ trợ ký tự rộng. macOS dùng ncurses đi kèm bộ công cụ phát triển. Trên Debian hoặc Ubuntu, cài gói `libncurses-dev`. Mở terminal tại thư mục `NetBid`.

```sh
make
./server 8080
```

Mở một terminal khác cho mỗi người dùng. Chạy tại cùng thư mục:

```sh
./client 127.0.0.1 8080
```

Nếu chạy client trên máy khác trong cùng LAN, thay `127.0.0.1` bằng địa chỉ IPv4 của máy chạy server. Client cần terminal tương tác hỗ trợ UTF-8. Kích thước 80 cột × 24 dòng cho đủ chỗ xem giá và diễn biến, với tối thiểu 48 × 21.

## Giao diện terminal

1. Đăng nhập bằng một tài khoản trong `accounts.txt`. Dùng `Tab` để chuyển ô và `Enter` để gửi.
2. Danh sách phòng tự cập nhật số người, trạng thái và món đang bán. Dùng `↑↓` để chọn, `Enter` để vào, `C` để tạo, `R` để tải lại và `L` để đăng xuất.
3. Trong phòng, dùng `B` để đặt giá, `M` để mua ngay, `S` để đăng bán và `D` để xem chi tiết món hiện tại. Màn hình hiển thị giá khởi điểm, giá hiện tại, giá mua ngay, mức đặt gợi ý, người dẫn đầu và thời gian đến mốc cảnh báo tiếp theo.
4. Nhấn `Q` để xem toàn bộ danh mục, gồm món đang bán, món chờ, món đã bán và món kết thúc chưa bán. Dùng `↑↓` để di chuyển qua các trang, `Enter` để xem chi tiết và `Esc` để quay lại. Có thể dùng `↑↓` để cuộn mô tả dài.
5. Khi xem phòng, màn hình kết quả xuất hiện lúc chốt, với nội dung riêng cho đấu giá thành công, mua ngay và kết thúc chưa bán. `Enter` hoặc `Esc` quay lại phòng. `K` mở lại kết quả gần nhất. Vật phẩm tiếp theo chạy theo đồng hồ của server trong lúc xem kết quả.
6. Khi đặt giá, `Tab` điền mức tối thiểu nếu mức đó còn dưới giá mua ngay, `Enter` gửi giá. Nếu người khác đặt trong lúc bạn đang nhập, giá tham chiếu tự cập nhật còn bản nháp được giữ nguyên. `Ctrl+X` thoát client.

Terminal từ 80 cột × 24 dòng hiển thị thông tin vật phẩm cạnh hàng đợi. Với cửa sổ hẹp hơn, dùng `Q` để xem danh sách và `D` để đọc chi tiết. Nhật ký hiện giờ địa phương khi client nhận sự kiện. Đồng hồ trên giao diện ước tính thời gian hiển thị từ mốc server gửi, và server quyết định thời điểm cảnh báo, chốt hoặc mở món tiếp theo.

Server đọc `accounts.txt` trong thư mục chạy. Dùng thông tin đăng nhập trong file này. Mỗi dòng tài khoản gồm tên người dùng và mật khẩu, cách nhau bằng dấu cách. Dòng bắt đầu bằng `#` là chú thích. Dữ liệu phòng, hàng đợi và giá được lưu trong bộ nhớ của phiên chạy server. Giao dịch trong bài thực hành kết thúc khi server công bố người mua và giá bán. Tài khoản mẫu và TCP văn bản dùng cho thực hành trên localhost hoặc LAN.

## Dữ liệu mẫu

Server nạp sẵn 3 phòng, mỗi phòng có 3 vật phẩm với mô tả, giá khởi điểm và giá mua ngay.

| Phòng | Vật phẩm mở bán đầu tiên |
|---|---|
| Góc công nghệ | Bàn phím cơ Keychron K2 |
| Ảnh phim & Sưu tầm | Máy ảnh phim Olympus Trip 35 |
| Nhà & Phong cách sống | Đèn bàn gốm men ngọc |

Phiên bán của từng phòng mẫu bắt đầu khi có người đầu tiên vào phòng. Vật phẩm mẫu do `NetBid` đăng, nên các tài khoản demo đều có thể đặt giá hoặc mua ngay. Dữ liệu mẫu được nạp lại mỗi lần khởi động server và có thể chỉnh trong `sample_data.h`.

Dùng `./server 8080 --empty` để khởi động với danh sách phòng trống. Có thể kết hợp với `--demo` để tăng tốc đồng hồ đấu giá.

## Các lệnh giao thức TCP

| Lệnh | Tác dụng |
|---|---|
| `LOGIN <tài khoản> <mật khẩu>` | Đăng nhập. Một tài khoản sử dụng một kết nối tại một thời điểm. |
| `ROOMS` | Liệt kê ID và tên phòng. |
| `CREATE <tên phòng>` | Tạo và tự vào phòng mới. |
| `JOIN <ID phòng>` | Vào một phòng có sẵn. Dùng `LEAVE` trước khi chuyển phòng. |
| `LEAVE` | Rời phòng hiện tại. |
| `LOBBY` | Danh sách phòng kèm số người, trạng thái và món đang bán. |
| `QUEUE` | Xem mục đang bán, tối đa ba mục sắp tới và mục chốt gần nhất trong phòng. |
| `ITEMS <offset>` | Xem một trang danh mục theo thứ tự đăng, gồm cả các mục đã chốt. Bắt đầu từ `ITEMS 0`. |
| `ITEM <ID vật phẩm>` | Xem chi tiết vật phẩm thuộc phòng hiện tại. |
| `STATUS` | Xem vật phẩm đang bán, giá hiện tại, giá mua ngay, người dẫn đầu, số vật phẩm chờ, tên vật phẩm kế tiếp, số cảnh báo đã phát và số giây đến cảnh báo tiếp theo. |
| `SELL <giá khởi điểm> <giá mua ngay> <tên>\|<mô tả>` | Đưa vật phẩm vào cuối hàng đợi của phòng. Giá là số nguyên dương tính bằng đồng. Giá mua ngay phải từ giá khởi điểm trở lên. |
| `BID <ID vật phẩm> <giá>` | Đặt giá cho vật phẩm đang bán. |
| `BUY <ID vật phẩm>` | Mua ngay vật phẩm đang bán với giá server đã lưu. |
| `LOGOUT` | Đăng xuất và rời phòng. |
| `QUIT` | Đóng kết nối. |

Client gửi các lệnh này đến server qua TCP khi người dùng thao tác trên giao diện. Bản tin dùng dấu cách giữa các tham số và dấu `|` giữa tên với mô tả trong lệnh `SELL`.

## Kịch bản demo

Khởi động server bằng `./server 8080 --empty`. Mở hai terminal, chạy `./client 127.0.0.1 8080` ở mỗi terminal và đăng nhập bằng hai tài khoản khác nhau.

1. Ở client thứ nhất, nhấn `C` để tạo phòng. Ở client thứ hai, chọn phòng đó và nhấn `Enter` để vào.
2. Ở client thứ nhất, nhấn `S` để đăng bàn phím với giá khởi điểm `100000` và giá mua ngay `250000`. Đăng tiếp chuột không dây với giá khởi điểm `50000` và giá mua ngay `150000`. Danh sách hàng đợi hiển thị chuột ở vị trí kế tiếp.
3. Ở client thứ hai, nhấn `B`, nhập `109999` và nhấn `Enter` để xem thông báo giá dưới bước tối thiểu. Sau đó nhấn `Tab` để điền `110000` rồi nhấn `Enter` để đặt giá.
4. Sau ba cảnh báo, màn hình kết quả công bố tài khoản thứ hai thắng bàn phím. Nhấn `Enter` để quay lại phòng và xem chuột đang bán.
5. Ở client thứ hai, nhấn `M` rồi `Enter` để mua chuột với giá 150.000 đồng. Nhấn `Q` để xem lại hai kết quả trong danh mục.

Để rút ngắn thời gian demo, chạy `./server 8080 --empty --demo`. Trong chế độ này, cảnh báo đầu tiên đến sau 6 giây và hai cảnh báo tiếp theo cách nhau 2 giây. Chuẩn bị sẵn các giá nhập trước khi mở bán.

## Luật và quy ước

- Vật phẩm đầu hàng đợi là vật phẩm đang mở bán. Khi chốt, server lấy vật phẩm tiếp theo theo thứ tự FIFO. Mỗi phòng có hàng đợi và đồng hồ riêng.
- Giá hiện tại ban đầu bằng giá khởi điểm. Mỗi lượt đặt phải cao hơn giá hiện tại ít nhất 10.000 đồng. Để giao dịch theo giá mua ngay, người dùng gửi `BUY`. Server từ chối lệnh `BID` có giá bằng hoặc vượt giá mua ngay. Người bán chỉ có thể bán vật phẩm của mình, còn người mua phải là tài khoản khác trong phòng.
- Tính từ lượt đặt hợp lệ gần nhất, cảnh báo xuất hiện ở giây 180, 210 và 240 khi vòng lặp server hoạt động bình thường. Server chốt ngay sau lần thứ ba. Giá hợp lệ trước mốc chốt đưa đồng hồ về mốc chờ 180 giây. Lệnh bị từ chối giữ nguyên đồng hồ.
- Với vật phẩm chưa có lượt đặt, đồng hồ bắt đầu lúc mở bán. Hết ba cảnh báo, server phát `EVENT UNSOLD` và mở vật phẩm tiếp theo.
- Khi rời phòng hoặc mất kết nối, người dùng giải phóng tư cách thành viên. Giá đã đặt vẫn gắn với tài khoản và có thể thắng. Khi hai lệnh mua đến gần nhau, lệnh hợp lệ được server xử lý trước chốt giao dịch. ID vật phẩm giúp server nhận ra lệnh dành cho vật phẩm đã chốt.
- Bản thực hành hỗ trợ tối đa 64 tài khoản, 64 kết nối và 32 phòng. Mỗi phòng có tối đa 32 vật phẩm đang mở bán hoặc chờ bán. Danh mục giữ cả kết quả đã chốt trong phiên chạy server.

## Ý tưởng triển khai và liên hệ với bài thực hành

| Tệp | Trách nhiệm |
|---|---|
| `server.c` | Mở socket TCP, nhận kết nối và dùng `poll()` để theo dõi socket lắng nghe lẫn các client. Mỗi kết nối có bộ đệm nhận và hàng đợi gửi riêng. |
| `auction.c` | Quản lý tài khoản, phiên, phòng và hàng đợi vòng. Xử lý các lệnh và quyết định khi nào mở hoặc chốt vật phẩm. |
| `io.c` | Tách bản tin theo ký tự xuống dòng. Giữ phần lệnh chưa nhận đủ và phần bản tin chưa gửi hết qua các lần đọc/ghi. |
| `client.c` | Kết nối TCP, dùng `poll()` để theo dõi bàn phím và socket, rồi chuyển dữ liệu đến trình xử lý phù hợp. |
| `client_state.c` | Chuyển thao tác thành lệnh TCP, đọc phản hồi và sự kiện, giữ trạng thái phòng để giao diện hiển thị. Khi đang trong phòng, client dùng `STATUS` để đồng bộ hàng đợi và mốc cảnh báo. |
| `terminal/ui.c` | Quản lý ncurses, điều hướng, biểu mẫu, thông báo và các hàm vẽ cơ bản. |
| `terminal/views.c` | Bố trí màn hình danh sách phòng, phòng đấu giá, danh mục, chi tiết và kết quả. |

**Multiplexing và I/O non-blocking** lấy ý tưởng từ HW7/Bài 1. Server chỉ theo dõi `POLLOUT` khi có dữ liệu chờ gửi. Nếu `send()` gửi thiếu, server giữ vị trí đã gửi và tiếp tục khi socket sẵn sàng. Hàng đợi gửi có giới hạn. Kết nối bị đóng nếu dữ liệu chờ gửi đầy, để một client đọc chậm không chặn các phòng khác.

**Giao thức theo dòng và phiên đăng nhập** lấy ý tưởng từ HW7/Bài 2. Mỗi lệnh và bản tin kết thúc bằng ký tự xuống dòng. `OK` và `ERR` là phản hồi riêng cho người gửi. `EVENT ITEM_OPEN`, `EVENT BID_UPDATED`, `EVENT WARNING`, `EVENT SOLD` và `EVENT UNSOLD` là thông báo chung cho thành viên trong phòng. Dòng `OK ROOMS` báo số dòng `ROOM` tiếp theo. Phản hồi `OK STATUS` có thêm trường ` | <tên vật phẩm kế tiếp>` sau mô tả nếu hàng chờ còn vật phẩm.

**Đồng hồ đấu giá** dùng `CLOCK_MONOTONIC`. Server tính thời gian còn lại đến hạn gần nhất trong các phòng và truyền vào `poll()` làm timeout. Khi thức dậy, server kiểm tra các mốc đến hạn, kể cả khi `poll()` thức dậy vì nhận lệnh. Cùng một vòng lặp xử lý lệnh, cập nhật giá và chốt vật phẩm, nên thay đổi trạng thái được thực hiện tuần tự.

Dùng `make clean` để xóa các tệp biên dịch.
