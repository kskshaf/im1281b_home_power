#include "data.h"

IM1281B_PARAM IM1281B_OUT = {
    0,
    0,
    0,
    0,
    0,
    0,
    0
};  //数据输出结构体实例

int check(enum sp_return result)
{
    char *error_message;

    switch (result) {
    case SP_ERR_ARG:
        log_error("Error: Invalid argument.");
        break;
    case SP_ERR_FAIL:
        error_message = sp_last_error_message();
        log_error("Error: Failed: %s", error_message != NULL ? error_message : "unknown error");
        if (error_message != NULL) {
            sp_free_error_message(error_message);
        }
        break;
    case SP_ERR_SUPP:
        log_error("Error: Not supported.");
        break;
    case SP_ERR_MEM:
        log_error("Error: Couldn't allocate memory.");
        break;
    case SP_OK:
    default:
        break;
    }
    return result;
}

static int report_file_error(const char *path, FileOutputResult result)
{
    if (result.status == FILE_OUTPUT_OK) {
        return 0;
    }
    log_error("category=output path=%s error=%s system=%s", path,
              file_output_status_string(result.status),
              strerror(result.system_error));
    return -1;
}

int publish_module_data(const Im1281bMeasurement *measurement)
{
    FileOutputResult result = file_output_write_measurement(
        IM1281B_DATA_PATH, measurement);

    if (report_file_error(IM1281B_DATA_PATH, result) != 0) {
        return -1;
    }
    IM1281B_OUT.U = measurement->voltage;
    IM1281B_OUT.I = measurement->current;
    IM1281B_OUT.P = measurement->power;
    IM1281B_OUT.E = measurement->energy;
    IM1281B_OUT.PF = measurement->power_factor;
    IM1281B_OUT.T = measurement->temperature;
    IM1281B_OUT.F = measurement->frequency;
    return 0;
}

// 将电源状态写入 html 文件，以供其他设备访问电源状态
int write_pw_status_to_html(const char *web_path, int status)
{
    const char *text;
    FileOutputResult result;

    if (web_path == NULL) {
        return 0;
    }

    text = status ? "ciallo-114514-power-off" : "ciallo-114514-status-ok";
    result = file_output_write_text(web_path, text, strlen(text));
    return report_file_error(web_path, result);
}

int error_to_data_file(void)
{
    return report_file_error(
        IM1281B_DATA_PATH,
        file_output_write_state(IM1281B_DATA_PATH, FILE_DATA_ERROR));
}
