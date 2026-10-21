/* 测试程序不使用文件系统。提供这些符号，避免 nosys 在链接时刷警告。 */
int _close(int file)
{
  (void)file;
  return -1;
}

int _fstat(int file, void *st)
{
  (void)file;
  (void)st;
  return 0;
}

int _getpid(void)
{
  return 1;
}

int _isatty(int file)
{
  (void)file;
  return 1;
}

int _kill(int pid, int sig)
{
  (void)pid;
  (void)sig;
  return -1;
}

int _lseek(int file, int offset, int whence)
{
  (void)file;
  (void)offset;
  (void)whence;
  return 0;
}

int _read(int file, char *ptr, int len)
{
  (void)file;
  (void)ptr;
  (void)len;
  return 0;
}

int _write(int file, char *ptr, int len)
{
  (void)file;
  (void)ptr;
  return len;
}

void *_sbrk(int incr)
{
  (void)incr;
  return (void *)-1;
}

void _exit(int status)
{
  (void)status;
  for (;;) {
  }
}
