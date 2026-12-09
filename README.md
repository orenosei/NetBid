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

Nếu chạy client trên máy khác trong cùng LAN, thay `127.0.0.1` bằng địa chỉ IPv4 của máy chạy server. Giao diện toàn màn hình dùng terminal UTF-8. Kích thước 80 cột × 24 dòng cho đủ chỗ xem giá và diễn biến, với tối thiểu 48 × 21.

## Giao diện terminal

1. Đăng nhập bằng tài khoản mẫu. Dùng `Tab` để chuyển ô và `Enter` để gửi.
2. Ở danh sách phòng, dùng phím mũi tên để chọn, `Enter` để vào, `C` để tạo phòng, `R` để tải lại và `L` để đăng xuất.
3. Trong phòng, dùng `S` để đăng bán, `B` để đặt giá, `M` để mở màn hình xác nhận mua ngay và `D` để xem đầy đủ mô tả. `R` cập nhật trạng thái, `Esc` quay lại hoặc rời phòng và `Ctrl+X` thoát.
4. Khi đặt giá, xem giá hiện tại, giá mua ngay, giá đặt tối thiểu và đồng hồ ngay trên biểu mẫu. Nhấn `Tab` để điền mức tối thiểu mới nhất và `Enter` để gửi. Nếu người khác đặt giá trong lúc bạn nhập, các mức tham chiếu tự cập nhật còn số đang nhập được giữ nguyên.
5. Trong phòng, hàng chờ hiển thị số lượng và tên vật phẩm kế tiếp. Dòng bên trên hiển thị “Bạn đang dẫn đầu”, “Bạn vừa bị vượt giá”, “Bạn đã thắng” hoặc “Bạn đã mua ngay” khi phù hợp. Mục **Diễn biến** giữ các lượt đặt giá, cảnh báo sắp chốt và kết quả. Mở hai terminal với hai tài khoản để thử giá cập nhật theo thời gian thực.

Chế độ nhập lệnh vẫn dùng được qua `./client 127.0.0.1 8080 --plain`. Client cũng tự dùng chế độ này khi nhận lệnh từ pipe hoặc khi đầu ra được chuyển hướng.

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

## Các lệnh trong chế độ `--plain`

| Lệnh | Tác dụng |
|---|---|
| `LOGIN <tài khoản> <mật khẩu>` | Đăng nhập. Một tài khoản sử dụng một kết nối tại một thời điểm. |
| `ROOMS` | Liệt kê ID và tên phòng. |
| `CREATE <tên phòng>` | Tạo và tự vào phòng mới. |
| `JOIN <ID phòng>` | Vào một phòng có sẵn. Dùng `LEAVE` trước khi chuyển phòng. |
| `LEAVE` | Rời phòng hiện tại. |
| `STATUS` | Xem vật phẩm đang bán, giá hiện tại, giá mua ngay, người dẫn đầu, số vật phẩm chờ, tên vật phẩm kế tiếp, số cảnh báo đã phát và số giây đến cảnh báo tiếp theo. |
| `SELL <giá khởi điểm> <giá mua ngay> <tên>\|<mô tả>` | Đưa vật phẩm vào cuối hàng đợi của phòng. Giá là số nguyên dương tính bằng đồng. Giá mua ngay phải từ giá khởi điểm trở lên. |
| `BID <ID vật phẩm> <giá>` | Đặt giá cho vật phẩm đang bán. |
| `BUY <ID vật phẩm>` | Mua ngay vật phẩm đang bán với giá server đã lưu. |
| `LOGOUT` | Đăng xuất và rời phòng. |
| `QUIT` | Đóng kết nối. |
| `HELP` | In hướng dẫn trong client. |

Dùng dấu cách giữa các tham số và dấu `|` giữa tên với mô tả trong lệnh `SELL`. Tên phòng và nội dung vật phẩm có thể chứa khoảng trắng và chữ tiếng Việt.

## Kịch bản demo bằng lệnh

Khởi động server với `./server 8080 --empty` và mở các client với `--plain` để nhập các lệnh dưới đây.

1. Dùng client thứ nhất để đăng nhập và tạo phòng.

   ```text
   LOGIN <tai_khoan_1> <mat_khau_1>
   CREATE Phong do cu
   ```

2. Dùng client thứ hai để vào phòng. Trong một phiên server mới, phòng đầu tiên có ID `1`.

   ```text
   LOGIN <tai_khoan_2> <mat_khau_2>
   ROOMS
   JOIN 1
   ```

3. Từ client thứ nhất, đăng hai vật phẩm. Server phát `EVENT ITEM_OPEN` cho bàn phím và xếp chuột ngay sau nó.

   ```text
   SELL 100000 250000 Ban phim co|Da su dung
   SELL 50000 150000 Chuot khong day|Kem dau USB
   ```

4. Từ client thứ hai, thử một giá dưới bước tối thiểu rồi đặt một giá hợp lệ.

   ```text
   BID 1 109999
   BID 1 110000
   ```

   Server trả `ERR BID_TOO_LOW` cho giá đầu và phát `EVENT BID_UPDATED` cho giá sau. Khi hết ba cảnh báo, server công bố tài khoản thứ hai thắng vật phẩm `1`, rồi tự mở vật phẩm `2`.

5. Sau khi thấy `EVENT ITEM_OPEN` cho vật phẩm thứ hai, gõ `BUY 2` ở client thứ hai. Server công bố `EVENT SOLD` với giá 150.000 đồng và phương thức `BUY_NOW`.

Để quay demo theo kịch bản này, chạy `./server 8080 --empty --demo` ngay từ đầu. Mốc chờ đầu tiên là 6 giây và hai mốc tiếp theo cách nhau 2 giây. Hãy chuẩn bị các lệnh trước khi đăng vật phẩm. Chế độ mặc định dùng 180 giây và 30 giây.

## Luật và quy ước

- Vật phẩm đầu hàng đợi là vật phẩm đang mở bán. Khi chốt, server lấy vật phẩm tiếp theo theo thứ tự FIFO. Mỗi phòng có hàng đợi và đồng hồ riêng.
- Giá hiện tại ban đầu bằng giá khởi điểm. Mỗi lượt đặt phải cao hơn giá hiện tại ít nhất 10.000 đồng. Để giao dịch theo giá mua ngay, người dùng gửi `BUY`. Server từ chối lệnh `BID` có giá bằng hoặc vượt giá mua ngay. Người bán chỉ có thể bán vật phẩm của mình, còn người mua phải là tài khoản khác trong phòng.
- Tính từ lượt đặt hợp lệ gần nhất, cảnh báo xuất hiện ở giây 180, 210 và 240 khi vòng lặp server hoạt động bình thường. Server chốt ngay sau lần thứ ba. Giá hợp lệ trước mốc chốt đưa đồng hồ về mốc chờ 180 giây. Lệnh bị từ chối giữ nguyên đồng hồ.
- Với vật phẩm chưa có lượt đặt, đồng hồ bắt đầu lúc mở bán. Hết ba cảnh báo, server phát `EVENT UNSOLD` và mở vật phẩm tiếp theo.
- Khi rời phòng hoặc mất kết nối, người dùng giải phóng tư cách thành viên. Giá đã đặt vẫn gắn với tài khoản và có thể thắng. Khi hai lệnh mua đến gần nhau, lệnh hợp lệ được server xử lý trước chốt giao dịch. ID vật phẩm giúp server nhận ra lệnh dành cho vật phẩm đã chốt.
- Bản thực hành hỗ trợ tối đa 64 tài khoản, 64 kết nối và 32 phòng. Mỗi phòng lưu tối đa 32 vật phẩm, tính cả vật phẩm đang mở bán.

## Ý tưởng triển khai và liên hệ với bài thực hành

| Tệp | Trách nhiệm |
|---|---|
| `server.c` | Mở socket TCP, nhận kết nối và dùng `poll()` để theo dõi socket lắng nghe lẫn các client. Mỗi kết nối có bộ đệm nhận và hàng đợi gửi riêng. |
| `auction.c` | Quản lý tài khoản, phiên, phòng và hàng đợi vòng. Xử lý các lệnh và quyết định khi nào mở hoặc chốt vật phẩm. |
| `io.c` | Tách bản tin theo ký tự xuống dòng. Giữ phần lệnh chưa nhận đủ và phần bản tin chưa gửi hết qua các lần đọc/ghi. |
| `client.c` | Kết nối TCP, dùng `poll()` để theo dõi bàn phím và socket, rồi chuyển dữ liệu đến trình xử lý phù hợp. |
| `client_state.c` | Chuyển thao tác thành lệnh TCP, đọc phản hồi và sự kiện, giữ trạng thái phòng để giao diện hiển thị. Khi đang trong phòng, client dùng `STATUS` để đồng bộ hàng đợi và mốc cảnh báo. |
| `terminal/ui.c` | Vẽ màn hình, hiển thị thông báo, đọc phím, điều khiển biểu mẫu và ẩn mật khẩu. |

**Multiplexing và I/O non-blocking** lấy ý tưởng từ HW7/Bài 1. Server chỉ theo dõi `POLLOUT` khi có dữ liệu chờ gửi. Nếu `send()` gửi thiếu, server giữ vị trí đã gửi và tiếp tục khi socket sẵn sàng. Hàng đợi gửi có giới hạn. Kết nối bị đóng nếu dữ liệu chờ gửi đầy, để một client đọc chậm không chặn các phòng khác.

**Giao thức theo dòng và phiên đăng nhập** lấy ý tưởng từ HW7/Bài 2. Mỗi lệnh và bản tin kết thúc bằng ký tự xuống dòng. `OK` và `ERR` là phản hồi riêng cho người gửi. `EVENT ITEM_OPEN`, `EVENT BID_UPDATED`, `EVENT WARNING`, `EVENT SOLD` và `EVENT UNSOLD` là thông báo chung cho thành viên trong phòng. Dòng `OK ROOMS` báo số dòng `ROOM` tiếp theo. Phản hồi `OK STATUS` có thêm trường ` | <tên vật phẩm kế tiếp>` sau mô tả nếu hàng chờ còn vật phẩm.

**Đồng hồ đấu giá** dùng `CLOCK_MONOTONIC`. Server tính thời gian còn lại đến hạn gần nhất trong các phòng và truyền vào `poll()` làm timeout. Khi thức dậy, server kiểm tra các mốc đến hạn, kể cả khi `poll()` thức dậy vì nhận lệnh. Cùng một vòng lặp xử lý lệnh, cập nhật giá và chốt vật phẩm, nên thay đổi trạng thái được thực hiện tuần tự.

Dùng `make clean` để xóa các tệp biên dịch.
