# Ba bộ dữ liệu ít tàu chạy xuyên tuyến

Mỗi bộ có đủ 18 ga. Thư mục short giữ dữ liệu mẫu; short-run chứa bản để thao tác.

| Bộ | Ngày mốc | Tàu | Tình huống chính | Cặp chạy đồng thời cùng chiều |
|---|---|---|---|---:|
| 01-current | 22/12/2026 | SE1, TN3, SE2, TN4 | Lịch demo đang sử dụng, 9 hạn chế | 19 |
| 02-headway | 24/12/2026 | TN31, SE33, SE32 | Tàu nhanh xuất phát sau tàu thường, giãn cách, vượt tại ga, ưu tiên và bảo trì | 12 |
| 03-maintenance | 26/12/2026 | SE41, TN43, SE42, HH44 | Ba mức ưu tiên, nhiều hạn chế liên tiếp, tranh ray và giao cắt | 17 |

## Mốc demo cụ thể

- **01-current:** 08:40 ngày 22/12, SE1 và TN3 cùng chạy Hà Nội – Phủ Lý. Lúc 00:15 ngày 23/12, SE2 và TN4 chờ tại Quảng Ngãi.
- **02-headway:** TN31 rời Hà Nội 07:00 ngày 24/12; SE33 rời 07:40 thay vì 07:20 để giữ giãn cách khi chạy nhanh hơn. Tại Ninh Bình, SE33 thông qua lúc 10:05 do ngừng khách. Tại Đông Hà, SE33 chờ phong tỏa Huế và giãn cách đến 20:10.
- **03-maintenance:** SE41 chuyển ray tại Phủ Lý, ngừng khách một phần tại Nam Định rồi chờ tại Ninh Bình. Ngày 27/12, TN43 chờ tại Đà Nẵng do tranh ray và nhường SE42; HH44 nhường tàu khách. SE41 chờ thêm 160 phút tại Nha Trang vì bảo trì khu gian Nha Trang – Biên Hòa.

Kiểm tra độc lập các cặp chiếm dụng ray, hướng đi ở khu gian, giãn cách vào và ra, và các khoảng bảo trì cho cả ba bộ đều đạt, không có xung đột theo mô hình với giãn cách cùng chiều 20 phút và đệm ngược chiều/ray ga 10 phút.

## Chạy chương trình

Tạo các bản làm việc từ thư mục mẫu nếu chưa có.

```powershell
foreach ($name in @("01-current", "02-headway", "03-maintenance")) {
    $target = "data/schedules/short-run/$name"
    if (!(Test-Path $target)) {
        New-Item -ItemType Directory -Force $target
        Copy-Item "data/schedules/short/$name/*.txt" -Destination $target
    }
}
```

```powershell
.\bin\TrainSchedulingFollowing20.exe --schedule data/schedules/short-run/01-current
.\bin\TrainSchedulingFollowing20.exe --schedule data/schedules/short-run/02-headway
.\bin\TrainSchedulingFollowing20.exe --schedule data/schedules/short-run/03-maintenance
```

Hoặc mở ứng dụng một lần và chọn bộ khác qua Nhà ga → Nạp lại từ file. Để tạo lại bản chạy, đóng ứng dụng và sao chép ba file txt từ thư mục mẫu tương ứng vào bản short-run.
