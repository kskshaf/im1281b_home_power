#ifndef DATA_H
#define DATA_H

#include "im1281b_home_power.h"
#include "file_output.h"
#include "protocol.h"

typedef struct {
    float U;  // 电压
    float I;  // 电流
    float P;  // 功率
    float E;  // 电能
    float PF; // 功率因数
    float T;  // 温度
    float F;  // 频率
} IM1281B_PARAM;

extern IM1281B_PARAM IM1281B_OUT;


int check(enum sp_return result);
int publish_module_data(const Im1281bMeasurement *measurement);
int write_pw_status_to_html(const char *web_path, int status);
int error_to_data_file(void);

#endif
