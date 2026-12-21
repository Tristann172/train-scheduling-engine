# Train Scheduling Engine

## Data structures and complexity

- `LinkedList<T>` is the common manually allocated singly linked container used
  for stations, trains, carriages, and stop schedules. Owning domain
  lists release their entity pointers before clearing their link nodes.
- `HashMap<K, V, HashFunc>` uses separate chaining and resizes its manually
  allocated bucket array. Station IDs and train codes are indexed for expected
  `O(1)` lookup; the built-in hash functions cover `int` and `std::string`.
- `MinHeap<T, Comparator>` is a manually allocated, doubling binary heap. It orders
  schedule events in `O(log E)` per insertion/removal and exposes the next event
  in `O(1)`.
- The scheduler queues station-track and single-track-block occupancy intervals,
  processes them chronologically, and uses a custom open-addressed resource
  table. Schedule changes increment a train revision and enqueue only that
  train's updated events. Older heap entries and resource reservations are
  skipped using lazy revision checks; the event heap is not rebuilt.

The project does not use STL container classes for these structures. Dynamic
arrays and linked nodes are owned and released by their respective classes.

## Lịch nhiều ngày, chỉnh sửa dữ liệu và bảo trì

Thời gian lịch trình là **số phút tuyệt đối tính từ ngày 0**; ví dụ `1500`
là ngày kế tiếp lúc `01:00`. Mô phỏng chạy từ chuyến sớm nhất đến hết lịch
trình, không quay vòng sau 1440 phút. Bảng lịch và đồng hồ hiển thị ngày thực tế.
Trong **Nhà ga**, nút **Mốc** dời toàn bộ lịch theo ngày được chọn.
Mặc định là 10/11/2026. Mốc được lưu ở dòng `EPOCH|DD/MM/YYYY` trong `trains.txt`.

Toàn bộ thao tác thêm/sửa/xóa được thực hiện trên giao diện SFML. Các ràng buộc
về tính duy nhất, thứ tự ga theo hướng tàu, thời gian đến/rời và sức chứa ray
được kiểm tra trước khi ghi. Khoảng bảo trì là `[bắt đầu, kết thúc)` theo phút
tuyệt đối; khi gặp bảo trì, bộ điều phối sẽ chuyển ray nếu có ray phù hợp,
nếu không sẽ dời lịch để tàu không sử dụng tài nguyên đang sửa.

Các lịch bảo trì được lưu trực tiếp trong `trains.txt` theo dạng
`MAINTENANCE|STATION|ga|0|bắt_đầu|kết_thúc`,
`MAINTENANCE|BLOCK|ga1|ga2|bắt_đầu|kết_thúc` hoặc
`MAINTENANCE|TRACK|ga|ray|bắt_đầu|kết_thúc`. Dòng toa trong `trains.txt` có dạng
`CARRIAGE|số_toa|loại_toa`; trường sức chứa cũ (nếu có) được bỏ qua.

## Giao diện

Thanh trên cùng có các màn sau, cửa sổ có thể phóng to tùy ý mà chữ vẫn sắc nét:

- **Nhà ga**: bản đồ Việt Nam rút gọn, bảng ga có tìm theo ID, thêm/sửa/xóa ga,
  quét xung đột và nạp lại từ file.
- **Tàu & lịch trình**: danh sách đoàn tàu, loại tàu đa hình, toa xe và bảng lịch
  dừng. Có thể thêm/sửa/xóa tàu, toa xe và điểm dừng trực tiếp trên giao diện.
- **Bảo trì & sự cố**: danh sách lịch bảo trì, đóng/mở ga, khu gian, ray và báo tàu
  trễ. Thao tác đóng/mở được lưu trực tiếp vào `trains.txt`.
- **Bản đồ mô phỏng**: tàu chạy trên bản đồ theo thời gian, xem toàn quốc hoặc từng
  miền, đoạn bảo trì có sọc đỏ vàng. Phím Space để chạy/dừng, mũi tên trái/phải để
  tua 15 phút.
- **Đồ thị**: tiến trình từng tàu so với lịch công bố và lý do tàu phải chờ.

Nhập ngày giờ dạng `DD/MM/YYYY HH:mm`, ví dụ `11/11/2026 01:00`.

- Trong **Tàu & lịch trình**, chọn một ga trung gian rồi bấm **Bỏ đón khách**.
  Ga vẫn dùng để tránh tàu. Chọn lại dòng này để khôi phục và nhập giờ dừng.
- Trong **Bảo trì & sự cố → Thêm lịch bảo trì**, chọn **Ngừng đón khách**
  để áp dụng cho mọi tàu trong khoảng bảo trì (`MAINTENANCE|SERVICE|ga|0|bắt_đầu|kết_thúc`).
  Tàu vẫn có thể thông qua hoặc dừng kỹ thuật.
- Xóa ga trung gian sẽ nối hai khu gian và điều phối lại. Cần xử lý trước
  các lịch bảo trì liên quan và các chuyến lấy ga đó làm điểm đầu hoặc cuối.
- Dòng `STOP` lưu giờ và ray dự kiến, thêm `|PASS` nếu đã bỏ đón khách.
  Mỗi lần điều phối, hệ thống tính lại giờ thực tế từ lịch dự kiến.
  Với dữ liệu cũ, các giờ đã ghi trong file được dùng làm lịch dự kiến.

## Dữ liệu

- `data/stations.txt`, `data/trains.txt`: dữ liệu vận hành, chương trình tự ghi
  lại sau khi điều phối hoặc CRUD trên giao diện.
- `data/timetable_base.txt`: lịch dự kiến để so sánh độ trễ, chương trình chỉ đọc.
- `data/schedules/previous/`: bản lưu lịch vận hành cũ, gồm SE1 đến SE4,
  dữ liệu ga và lịch công bố tra cứu ngày 08/11/2026, ngày mốc 10/11/2026.
- `data/schedules/test/`: bản mẫu của lịch kiểm thử đang được sử dụng,
  gồm 7 tàu với lịch giả lập và ngày mốc 21/12/2026.
- Số ray trong `data/stations.txt` là số ước lượng từ OpenStreetMap, không phải số liệu
  chính thức. Các khoảng bảo trì được lưu trong `data/trains.txt`.
- `data/map_data.txt`: đường bờ biển và đường ray lấy từ Natural Earth, tọa độ ga đối
  chiếu với OpenStreetMap. Ga mới được đặt lên tuyến theo lý trình.
- `assets/fonts`: font Barlow và Arial (giấy phép SIL OFL của Barlow xem `OFL.txt`).

## Kiểm thử lịch chạy mẫu

Lịch thử ngày 21–22/12/2026 có 7 tàu đi qua 18 ga thực hiện các tình huống sau.

| Tình huống | Tàu và vị trí | Kết quả ban đầu sau điều phối |
|---|---|---|
| Bảo trì một ray | SE11 tại Phủ Lý | Đổi ray 1 sang ray 2, đón khách 09:00–09:05 |
| Ngừng đón khách và đóng khu gian | SE11 tại Nam Định | Dừng kỹ thuật 09:40–10:35 |
| Ngừng đón khách | SE11 tại Ninh Bình | Thông qua lúc 11:10 |
| Hai ray cùng bảo trì | TN13 tại Tam Kỳ | Chờ ở Đà Nẵng đến 10:40, vào Tam Kỳ lúc 12:00 |
| Phong tỏa ga | SE17 tại Huế | Chờ ở Đông Hà, đến Huế lúc 18:30 |
| Xung đột cùng chiều | TN11 và SE11 | TN11 chờ tại Hà Nội, xuất phát lúc 09:10 |
| Xung đột ngược chiều và ưu tiên | HH12 và SE17 | HH12 chờ SE17 đến Đà Nẵng, xuất phát lúc 21:20 |
| Hành trình qua ngày | SE13 tại Tuy Hòa | Thông qua lúc 00:10 ngày 22/12 |
| Chạy theo lịch | SE15 | Đến Đồng Hới lúc 22:55 đúng lịch |

Trong **Bảo trì & sự cố**, mở lại ray 1 tại Phủ Lý để SE11 về ray dự kiến,
hoặc báo SE15 trễ 20 phút tại Vinh để xem lịch được dời tiếp đến Đồng Hới.
Có thể thử bỏ đón khách của SE13 tại Dĩ An hoặc xóa ga Biên Hòa để kiểm tra
quy trình điều phối sau thay đổi. Nếu xóa ga Huế hoặc Hà Nội, ứng dụng sẽ chặn
vì tương ứng còn lịch bảo trì hoặc có chuyến lấy ga đó làm ga đầu.

Muốn khôi phục một lịch mẫu, lưu và thoát chương trình trước, rồi chạy một trong
hai lệnh sau từ thư mục gốc của dự án. Mỗi lệnh thay toàn bộ ba file dữ liệu đang dùng.

```powershell
# Khôi phục lịch vận hành cũ
Copy-Item data/schedules/previous/*.txt -Destination data -Force
# Đặt lại lịch kiểm thử về trạng thái ban đầu
Copy-Item data/schedules/test/*.txt -Destination data -Force
```

## Bộ đánh giá ngày 22–23/12/2026

Mã tàu kết thúc bằng số lẻ chạy Bắc → Nam, số chẵn chạy Nam → Bắc.
Giao diện tự xác định hướng từ mã. Khi nạp bộ lịch cũ có mã chưa khớp,
chương trình đồng bộ mã giữa lịch tàu và lịch tham chiếu, giữ nguyên hướng
và các mốc giờ; bản gốc được lưu với hậu tố `.before-direction`.

Bộ lịch mới gồm 8 tàu và 11 khoảng hạn chế. Xem danh sách kịch bản, giờ dự kiến
và kết quả sau điều phối tại [data/schedules/evaluation/README.md](data/schedules/evaluation/README.md).

Sau khi biên dịch, có thể chọn thư mục dữ liệu riêng bằng tham số `--schedule`:

```powershell
.\bin\TrainScheduling.exe --schedule data/schedules/evaluation-parity-run
```

Các tệp trong `evaluation-parity-run` được cập nhật khi thao tác, nên có thể lấy lại
bộ mẫu từ thư mục `evaluation` sau khi thoát ứng dụng.

## Biên dịch

Cần SFML 3.1 và C++17. Cấu trúc thư mục chính gồm `src/` (mã nguồn), `include/`
(header), `data/` (dữ liệu), `assets/` (font), `tools/` (công cụ) và `bin/` (DLL).
Với MinGW, có thể biên dịch trực tiếp:

```text
g++ -std=c++17 src/main.cpp src/FileManager.cpp src/GraphicalSimulationEngine.cpp src/GuiMenu.cpp src/MapData.cpp src/StationList.cpp src/TrainList.cpp src/UiKit.cpp -Iinclude -IC:/SFML-3.1.0/include -LC:/SFML-3.1.0/lib -lsfml-graphics -lsfml-window -lsfml-system -o bin/TrainScheduling.exe
```

Hoặc dùng CMake 3.21+:

```text
cmake -S . -B build -DSFML_DIR=C:/SFML-3.1.0/lib/cmake/SFML
cmake --build build
```

Chạy từ thư mục gốc của dự án để các đường dẫn dữ liệu và font được phân giải đúng.
Với lệnh MinGW, chạy `.\bin\TrainScheduling.exe`; với CMake chạy
`.\build\bin\TrainScheduling.exe`. CMake tự sao chép SFML DLL cạnh file chạy.
Có thể đặt `SFML_DIR` trỏ tới thư mục cấu hình SFML của máy. Với MSVC cần bật `/utf-8`.

