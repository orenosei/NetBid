#ifndef SAMPLE_DATA_H
#define SAMPLE_DATA_H

#include <stdint.h>

typedef struct {
    const char *name;
    const char *description;
    int64_t starting_price;
    int64_t buy_now;
} SampleItem;

static const struct {
    const char *name;
    SampleItem items[3];
} sample_rooms[] = {
    {
        "Góc công nghệ",
        {
            {"Bàn phím cơ Keychron K2",
             "Bố cục 75%, đèn nền trắng, kết nối Bluetooth hoặc USB-C. Kèm cáp và hộp gốc.",
             650000, 1190000},
            {"Chuột Logitech MX Master 3S",
             "Chuột không dây màu than chì, cuộn MagSpeed và nút bấm êm. Kèm đầu thu USB.",
             790000, 1390000},
            {"Màn hình Dell UltraSharp 24 inch",
             "Tấm nền IPS Full HD, chân đế chỉnh độ cao. Kèm cáp nguồn và DisplayPort.",
             1050000, 1790000}
        }
    },
    {
        "Ảnh phim & Sưu tầm",
        {
            {"Máy ảnh phim Olympus Trip 35",
             "Máy ảnh 35 mm thân bạc, ống kính Zuiko 40 mm. Bộ đếm khung và cần lên phim hoạt động.",
             850000, 1550000},
            {"Máy nghe đĩa Sony Walkman",
             "Máy nghe CD cầm tay màu bạc, có chống sốc. Kèm tai nghe dây và túi vải.",
             320000, 690000},
            {"Bộ bưu thiếp Hà Nội xưa",
             "Mười hai bưu thiếp in ảnh phố cổ và tàu điện, đựng trong phong bì giấy kraft.",
             90000, 230000}
        }
    },
    {
        "Nhà & Phong cách sống",
        {
            {"Đèn bàn gốm men ngọc",
             "Đế gốm thủ công màu xanh ngọc, chụp vải lanh. Ánh sáng vàng ấm, hợp góc đọc sách.",
             240000, 580000},
            {"Bộ pha cà phê V60",
             "Phễu sứ trắng, bình thủy tinh 600 ml và giấy lọc. Đủ đồ để bắt đầu pha pour-over.",
             190000, 410000},
            {"Khay gỗ óc chó thủ công",
             "Khay dài 28 cm, phủ dầu bảo vệ. Dùng để đựng đồng hồ, chìa khóa và phụ kiện.",
             140000, 320000}
        }
    }
};

#endif
