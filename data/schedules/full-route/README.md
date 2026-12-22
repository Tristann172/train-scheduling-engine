# Demo 4 tàu chạy xuyên tuyến

> Các giờ và số liệu bên dưới ghi lại kết quả của phiên bản giãn cách nối đuôi 10 phút. Bản hiện tại dùng 20 phút nên thời gian điều phối có thể thay đổi.

Ngày mốc 22/12/2026. Bốn đoàn tàu qua đủ 18 ga. SE1 và TN3 chạy Hà Nội – Sài Gòn, SE2 và TN4 chạy chiều ngược lại. Có 9 lịch hạn chế. Dữ liệu giả lập, giờ chạy được tính theo phút.

| Trường hợp | Vị trí | Kết quả quan sát |
|---|---|---|
| Nối đuôi cùng chiều | Hà Nội – Phủ Lý, 08:40 ngày 22/12 | SE1 và TN3 cùng chạy, rời ga 08:00 và 08:20 |
| Tàu sau nhanh hơn | Sài Gòn – Dĩ An | TN4 chờ 5 phút, rời 09:15 sau SE2 |
| Bảo trì một ray | SE1, Phủ Lý | 09:00–09:05, sang ray 2 |
| Thương mại + kỹ thuật đỏ | SE1, Nam Định | 09:40–10:20, 5 phút đón khách và 35 phút chờ |
| Dừng kỹ thuật đỏ | SE1, Ninh Bình | 10:55–11:35, ngừng khách và chờ khu gian |
| Dừng kỹ thuật xanh | TN3, Ninh Bình | 11:05–11:45, điểm thông qua theo lịch nhưng phải chờ |
| Dừng thương mại có chờ | SE1, Đông Hà | 20:40–21:20, chờ Huế mở cửa rồi đi |
| Phong tỏa ga | Huế | SE1 đến 22:30 ngày 22/12 khi ga mở |
| Cả hai ray bảo trì | Tam Kỳ | SE1 chờ tại Đà Nẵng, đến lúc 02:40 ngày 23/12 |
| Tranh ray và nhường ngược chiều | Đà Nẵng – Tam Kỳ – Quảng Ngãi | TN3, SE2 và TN4 phải điều phối lại, xem lý do chờ |
| Thông qua xanh | SE1, Tam Kỳ | 02:40 ngày 23/12 theo lịch PASS |
| Thông qua đỏ | SE1, Tuy Hòa | 08:30 ngày 23/12, bỏ đón khách do bảo trì |
| Thương mại đúng giờ | SE1, ga xuất phát | Rời Hà Nội đúng 08:00 |

## Kết quả sau điều phối

| Tàu | Ga cuối | Giờ dự kiến | Giờ thực tế | Trễ |
|---|---|---|---|---|
| SE1 | Sài Gòn | 23/12 16:35 | 23/12 18:15 | 100 phút |
| TN3 | Sài Gòn | 23/12 16:50 | 24/12 04:15 | 685 phút |
| SE2 | Hà Nội | 23/12 17:35 | 23/12 23:55 | 380 phút |
| TN4 | Hà Nội | 23/12 17:40 | 24/12 03:05 | 565 phút |

## Kiểm thử tương tác

- Mở lại lịch ngừng khách tại Nam Định, kiểm tra SE1 phục vụ đủ 10 phút.
- Báo SE1 trễ 20 phút tại Hà Nội, kiểm tra các giờ được điều phối lại.
- Mở lại từng ray tại Tam Kỳ hoặc phong tỏa Huế, quan sát giờ chờ thay đổi.
- Bỏ điểm đón khách tại Vinh của SE1 hoặc xóa ga trung gian không có hạn chế, kiểm tra lịch toàn tuyến.

Chạy từ thư mục gốc, dùng bản sao để thay đổi dữ liệu qua GUI.

```powershell
if (!(Test-Path data/schedules/full-route-run)) {
    New-Item -ItemType Directory data/schedules/full-route-run
    Copy-Item data/schedules/full-route/*.txt -Destination data/schedules/full-route-run
}
.\bin\TrainSchedulingFollowing.exe --schedule data/schedules/full-route-run
```

Kiểm thử tự động đã xác nhận không có xung đột ray, khu gian và bảo trì theo quy tắc giãn cách 10 phút của mô phỏng.
