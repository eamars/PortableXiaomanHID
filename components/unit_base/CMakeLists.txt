# What every device's code starts from: the build-time settings they share, the log kept for the remote control, why the
# device last stopped
idf_component_register(SRCS log_ring.c crash_report.c
                       INCLUDE_DIRS include
                       REQUIRES heap esp_common
                       PRIV_REQUIRES espcoredump esp_system log)
