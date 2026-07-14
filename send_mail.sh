#!/usr/bin/bash
set -eu

config_file=${IM1281B_MAIL_ENV_FILE:-/etc/im1281b/send_mail.env}
if [[ -r "$config_file" ]]; then
    # shellcheck source=/dev/null
    . "$config_file"
elif [[ -n ${IM1281B_MAIL_ENV_FILE:-} ]]; then
    printf 'send_mail: cannot read configuration: %s\n' "$config_file" >&2
    exit 2
fi

event_code=${1:-}
home_power_file=${2:-${IM1281B_ALARM_DATA_PATH:-/run/im1281b/alarm_data}}
battery_file=${IM1281B_BATTERY_DATA_PATH:-}
mail_to=${IM1281B_MAIL_TO:-}
mail_cc=${IM1281B_MAIL_CC:-}
msmtp_bin=${IM1281B_MSMTP_BIN:-msmtp}
timeout_bin=${IM1281B_TIMEOUT_BIN:-timeout}
mail_timeout_seconds=${IM1281B_MAIL_TIMEOUT_SECONDS:-8}
needs_home_data=false

case "$event_code" in
    0|1|2|3|4|5|6|7|8|10|13) needs_home_data=true ;;
    11|12|20|21|22|23|30|31) ;;
    *)
        printf 'send_mail: unknown event code: %s\n' "${event_code:-<empty>}" >&2
        exit 2
        ;;
esac

if [[ -z "$mail_to" ]]; then
    printf 'send_mail: IM1281B_MAIL_TO is not configured\n' >&2
    exit 2
fi
case "$mail_timeout_seconds" in
    ""|*[!0-9]*)
        printf 'send_mail: invalid mail timeout: %s\n' "$mail_timeout_seconds" >&2
        exit 2
        ;;
esac
if (( mail_timeout_seconds < 1 || mail_timeout_seconds > 30 )); then
    printf 'send_mail: mail timeout must be between 1 and 30 seconds\n' >&2
    exit 2
fi

U=None
I=None
P=None
T=None

if [[ "$needs_home_data" == true ]]; then
    if [[ ! -r "$home_power_file" ]]; then
        printf 'send_mail: cannot read alarm snapshot: %s\n' \
            "$home_power_file" >&2
        exit 1
    fi
    while IFS='=' read -r key value; do
        case "$key" in
            U) U=$value ;;
            I) I=$value ;;
            P) P=$value ;;
            T) T=$value ;;
        esac
    done < "$home_power_file"
fi

read_battery_data()
{
    local key
    local value

    BAT_T=None
    BAT_V=None
    if [[ -z "$battery_file" || ! -r "$battery_file" ]]; then
        printf 'send_mail: cannot read battery snapshot: %s\n' \
            "${battery_file:-<unset>}" >&2
        return 1
    fi
    while IFS='=' read -r key value; do
        case "$key" in
            T) BAT_T=$value ;;
            V) BAT_V=$value ;;
        esac
    done < "$battery_file"
}

send_mail()
{
    local subject=$1
    local body=${2:-}
    local include_cc=${3:-no}
    local status
    local -a recipients=("$mail_to")

    if [[ "$include_cc" == yes && -n "$mail_cc" ]]; then
        recipients+=("$mail_cc")
    fi
    if {
        printf 'Subject: %s\n\n' "$subject"
        printf '%b' "$body"
        printf '\n时间：%s\n' "$(date '+%Y/%m/%d %H:%M:%S')"
    } | "$timeout_bin" --kill-after=2s "${mail_timeout_seconds}s" \
            "$msmtp_bin" "${recipients[@]}"; then
        return 0
    else
        status=$?
    fi
    printf 'send_mail: delivery failed (event=%s status=%d)\n' \
        "$event_code" "$status" >&2
    return "$status"
}

case "$event_code" in
    0)
        send_mail "电压恢复正常" \
            "电压=$U\n电流=$I\n功率=$P\n温度=$T\n" yes
        ;;
    1)
        send_mail "停电通知" \
            "已断电\n\n电压=$U\n电流=$I\n功率=$P\n温度=$T\n" yes
        ;;
    2)
        send_mail "电压过低" \
            "电压=$U\n电流=$I\n功率=$P\n温度=$T\n" yes
        ;;
    3)
        send_mail "电压过高" \
            "电压=$U\n电流=$I\n功率=$P\n温度=$T\n" yes
        ;;
    4)
        send_mail "警告: 模块温度过高!!!!!!" \
            "温度=$T\n功率=$P\n电压=$U\n电流=$I\n" yes
        ;;
    5)
        send_mail "警告: 插座负荷过高!!!!!!" \
            "温度=$T\n功率=$P\n电压=$U\n电流=$I\n" yes
        ;;
    6)
        printf 'send_mail: event 6 is deprecated; use 7 or 8\n' >&2
        send_mail "温度或功率已恢复正常" \
            "电压=$U\n电流=$I\n功率=$P\n温度=$T\n" yes
        ;;
    7)
        send_mail "模块温度已恢复正常" \
            "温度=$T\n功率=$P\n电压=$U\n电流=$I\n" yes
        ;;
    8)
        send_mail "插座负荷已恢复正常" \
            "功率=$P\n温度=$T\n电压=$U\n电流=$I\n" yes
        ;;
    10)
        send_mail "IM1281B: 与模块通信失败，请检查设备状态!"
        ;;
    11)
        send_mail "INA226: 与模块通信失败，请检查设备状态!"
        ;;
    12)
        send_mail "AHT30: 与模块通信失败，请检查设备状态!"
        ;;
    13)
        send_mail "IM1281B: 与模块通信已恢复" \
            "电压=$U\n电流=$I\n功率=$P\n温度=$T\n"
        ;;
    20)
        read_battery_data
        send_mail "警告: 电池电压过低!!!!!!" \
            "系统即将关机!!!\n电池电压: $BAT_V伏\n电池温度: $BAT_T度\n"
        ;;
    21)
        read_battery_data
        send_mail "警告: 电池电压过高!!!!!!" \
            "电池电压: $BAT_V伏\n电池温度: $BAT_T度\n" yes
        ;;
    22)
        read_battery_data
        send_mail "警告: 电池已断开!!!" \
            "电池电压: $BAT_V伏\n电池温度: $BAT_T度\n"
        ;;
    23)
        read_battery_data
        send_mail "电池电压已恢复正常" \
            "电池电压: $BAT_V伏\n电池温度: $BAT_T度\n"
        ;;
    30)
        read_battery_data
        send_mail "警告: 电池端温度过高!!!!!!" \
            "电池温度: $BAT_T度\n电池电压: $BAT_V伏\n"
        ;;
    31)
        read_battery_data
        send_mail "电池端温度已恢复正常" \
            "电池温度: $BAT_T度\n电池电压: $BAT_V伏\n"
        ;;
esac
