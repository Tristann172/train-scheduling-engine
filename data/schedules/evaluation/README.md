# Bộ lịch đánh giá PBL2

> Các giờ và số liệu bên dưới ghi lại kết quả của phiên bản giãn cách nối đuôi 10 phút. Bản hiện tại dùng 20 phút nên thời gian điều phối có thể thay đổi.

Dữ liệu giả lập ngày 22–23/12/2026, 18 ga, 8 tàu và 11 khoảng hạn chế.
Thư mục `evaluation` lưu bộ lịch gốc. Bản `following-run` để thao tác trong ứng dụng.

## Chạy bản đánh giá

Từ thư mục gốc dự án, sau khi biên dịch:

```powershell
.\bin\TrainSchedulingFollowing.exe --schedule data/schedules/following-run
```

Mọi thao tác sửa, xóa, báo trễ, thêm bảo trì và lưu đều được ghi vào bản đánh giá đang chạy.

## Các kịch bản cần quan sát

Tất cả các giờ không ghi ngày đều thuộc ngày 22/12/2026.

| Tàu và ga | Điều kiện | Kết quả sau điều phối |
|---|---|---|
| SE21 – Phủ Lý | Ray 1 bảo trì 08:50–09:20 | Đón khách 09:00–09:05, đổi sang ray 2 |
| SE21 – Nam Định | Ngừng đón khách 09:45–10:05 và đóng khu gian đi Ninh Bình 09:40–10:20 | Đến 09:40, rời 10:20. Đón khách 5/10 phút, chờ 35 phút, **Thương mại + KT** màu đỏ |
| SE21 – Ninh Bình | Ngừng đón khách 10:45–11:25 và đóng khu gian đi Thanh Hóa 10:45–11:35 | **Dừng kỹ thuật** màu đỏ, 10:55–11:35, chờ 40 phút |
| TN21 – Hà Nội | Cùng chiều với SE21, cần giãn cách 10 phút | Rời đúng 08:20, sau SE21 20 phút. Lúc 08:40 hai tàu cùng chạy đến Phủ Lý |
| TN21 – Nam Định | Chờ khu gian và giữ giãn cách | Đến 10:10, đón khách 5 phút, chờ bảo trì 5 phút rồi chờ SE21 thêm 10 phút, đi 10:30 |
| TN21 – Ninh Bình | Ngừng khách, đóng khu gian và giữ giãn cách | Đến 11:10, chờ bảo trì 25 phút và giãn cách 10 phút, rời 11:45 |
| SE25 – Đông Hà | Ga Huế phong tỏa 16:45–18:00; Đông Hà ngừng khách 16:00–16:30 sau thời gian đón khách dự kiến | **Thương mại**, đón khách 15:40–15:50, chờ thêm 60 phút đến 16:50, đến Huế 18:00. Ngừng khách trong giờ chờ không xóa 10 phút đón khách đã hoàn thành |
| HH22 – Đà Nẵng | Ngược chiều với SE25, ưu tiên thấp | Rời 20:50 thay cho 18:00, chờ 170 phút |
| HH22 – Đông Hà | Giá trị PASS trong lịch | **Thông qua** màu xanh lúc 00:40 ngày 23/12 |
| SE23 – Tuy Hòa | Ngừng đón khách 21:50–22:20 | **Thông qua** màu đỏ lúc 22:00; đến Sài Gòn sớm 5 phút |
| TN27 – Tam Kỳ | PASS và khu gian đi Quảng Ngãi đóng 09:00–09:45 | **Dừng kỹ thuật** màu xanh, 09:15–09:45 |
| SE27 – Tam Kỳ | Hai ray cùng bảo trì; ray 1 mở lúc 12:00, ray 2 mở lúc 12:15 | Đến Tam Kỳ lúc 12:00, đón khách trên ray 1; chờ trước đó tại Đà Nẵng |
| TN25 – Vinh | Không có xung đột hoặc hạn chế liên quan | **Thương mại** 08:50–09:00, đúng lịch |

## Kiểm tra thay đổi trực tiếp

- Mở lại lịch ngừng đón khách Nam Định. SE21 đón khách đủ 10 phút, trạng thái Thương mại, chờ 30 phút; khu gian vẫn đóng đến 10:20.
- Mở lại ray 1 Phủ Lý. SE21 có thể trở lại ray dự kiến khi tính lại lịch.
- Mở lại phong tỏa Huế. Quan sát thời gian chờ của SE25 và HH22 thay đổi.
- Báo TN25 trễ 20 phút tại Vinh. Kiểm tra giờ dự kiến và giờ mới.
- Thử xóa Hà Nội hoặc Huế. Hệ thống chặn ga đầu hành trình hoặc ga có hạn chế liên quan.
- Thử bỏ điểm đón khách tại Dĩ An của SE23 và khôi phục điểm dừng. Thử xóa ga Biên Hòa để xem điều phối lại.

## Kết quả kiểm tra lúc chưa chỉnh sửa

| Tàu | Ga cuối | Giờ dự kiến | Giờ sau điều phối | Chênh lệch |
|---|---|---|---|---|
| SE21 | Thanh Hóa | 11:35 | 12:40 | +65 phút |
| TN21 | Thanh Hóa | 12:05 | 12:50 | +45 phút |
| SE25 | Đà Nẵng | 19:40 | 20:40 | +60 phút |
| HH22 | Đồng Hới | 23:35 | 02:25 ngày 23/12 | +170 phút |
| SE23 | Sài Gòn | 08:20 ngày 23/12 | 08:15 ngày 23/12 | -5 phút |
| TN27 | Quảng Ngãi | 10:50 | 11:20 | +30 phút |
| SE27 | Diêu Trì | 15:20 | 16:00 | +40 phút |
| TN25 | Đồng Hới | 12:30 | 12:30 | 0 phút |

So với mốc `c5e9bc2`, TN21 đến sớm hơn 65 phút (12:50 thay cho 13:55).
Bảy tàu còn lại giữ nguyên giờ đến. Tổng độ trễ tại ga cuối của các tàu đến muộn giảm từ 475 xuống 410 phút. SE23 đến sớm 5 phút được tính riêng.
TN21 chờ thêm 50 phút nhưng bỏ 5 phút đón khách tại Ninh Bình, nên trễ 45 phút.

Kiểm tra tự động các khoảng chiếm dụng ray, khu gian và lịch phong tỏa (có giãn cách 10 phút) cho kết quả 0 xung đột trong bộ lịch này.

Khi muốn đặt lại bản đang chạy, thoát ứng dụng trước rồi sao chép ba tệp mẫu.

```powershell
Copy-Item data/schedules/evaluation/*.txt -Destination data/schedules/following-run -Force
```

