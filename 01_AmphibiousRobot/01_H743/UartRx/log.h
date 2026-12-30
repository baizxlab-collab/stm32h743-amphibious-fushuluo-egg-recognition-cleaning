#ifndef ROBOT_LOG_H
#define ROBOT_LOG_H

// 输出一条带 [INFO] 前缀和换行的日志。只在普通程序上下文调用。
void Log_Info(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif
