#pragma once
void dirs_init(void);
void dirs_changed(void); // something was created, renamed or removed, or the current folder is another
void *ib2_opendir(char *path);
void *ib2_readdir(void *dir);
int ib2_closedir(void *dir);
void dirs_report(void);
