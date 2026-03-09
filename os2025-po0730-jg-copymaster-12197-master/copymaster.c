#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <dirent.h>
#include <time.h>

#include "options.h"

void FatalError(char c, const char* msg, int exit_status);
void PrintCopymasterOptions(struct CopymasterOptions* cpm_options);

static char pick_error_code(const struct CopymasterOptions* o) {
    if (o->create) return 'c';
    if (o->overwrite) return 'o';
    if (o->append) return 'a';
    if (o->fast) return 'f';
    if (o->slow) return 's';
    return 'B';
}

static int base_exit_status(const struct CopymasterOptions* o) {
    if (o->overwrite) return 24;
    if (o->append)    return 22;
    if (o->create)    return 23;
    return 21;
}

static int has_flag(int argc, char **argv, const char *shortf, const char *longf) {
    for (int i=1;i<argc;i++) if (strcmp(argv[i],shortf)==0 || (longf && strcmp(argv[i],longf)==0)) return 1;
    return 0;
}
static char* arg_after(int argc, char **argv, const char *shortf, const char *longf) {
    for (int i=1;i<argc-1;i++) if (strcmp(argv[i],shortf)==0 || (longf && strcmp(argv[i],longf)==0)) return argv[i+1];
    return NULL;
}

static int apply_symbolic_umask(const char *spec) {
    if (!spec) return -1;
    mode_t cur = umask(0);
    umask(cur);
    mode_t mask = cur;
    const char *p = spec;
    while (*p) {
        int classes = 0;
        int saw_class = 0;
        while (*p=='u' || *p=='g' || *p=='o') {
            saw_class = 1;
            if (*p=='u') classes |= 1;
            else if (*p=='g') classes |= 2;
            else classes |= 4;
            p++;
        }
        if (!saw_class) classes = 1|2|4;
        if (*p!='+' && *p!='-') return -1;
        char op = *p++;
        if (!(*p=='r'||*p=='w'||*p=='x')) return -1;
        while (*p=='r'||*p=='w'||*p=='x') {
            int bit_u=0, bit_g=0, bit_o=0;
            if (*p=='r'){ bit_u=S_IRUSR; bit_g=S_IRGRP; bit_o=S_IROTH; }
            else if (*p=='w'){ bit_u=S_IWUSR; bit_g=S_IWGRP; bit_o=S_IWOTH; }
            else { bit_u=S_IXUSR; bit_g=S_IXGRP; bit_o=S_IXOTH; }
            if (classes & 1) mask = (op=='+') ? (mask & ~bit_u) : (mask | bit_u);
            if (classes & 2) mask = (op=='+') ? (mask & ~bit_g) : (mask | bit_g);
            if (classes & 4) mask = (op=='+') ? (mask & ~bit_o) : (mask | bit_o);
            p++;
        }
        if (*p==',') p++;
        else if (*p!='\0') return -1;
    }
    umask(mask);
    return 0;
}

int main(int argc, char* argv[])
{
    struct CopymasterOptions cpm_options = ParseCopymasterOptions(argc, argv);
    PrintCopymasterOptions(&cpm_options);

    if (cpm_options.fast && cpm_options.slow) {
        fprintf(stderr, "KONFLIKT PREPINACOV\n");
        exit(42);
    }
    if (cpm_options.create && cpm_options.overwrite) {
        fprintf(stderr, "KONFLIKT PREPINACOV\n");
        exit(42);
    }

    if (has_flag(argc,argv,"-K","--link")) {
        if (access(cpm_options.infile, F_OK) != 0) {
            fprintf(stderr, "K: %d: %s: VSTUPNY SUBOR NEEXISTUJE\n", errno, strerror(errno));
            exit(30);
        }
        if (access(cpm_options.outfile, F_OK) == 0) {
            fprintf(stderr, "K: %d: %s: VYSTUPNY SUBOR UZ EXISTUJE\n", errno, strerror(errno));
            exit(30);
        }
        if (link(cpm_options.infile, cpm_options.outfile) != 0) {
            fprintf(stderr, "K:%d:%s:INA CHYBA\n", errno, strerror(errno));
            exit(30);
        }
        return 0;
    }

    if (has_flag(argc,argv,"-D","--directory")) {
        DIR *dir = opendir(cpm_options.infile);
        if (!dir) FatalError('D', "VSTUPNY SUBOR NIE JE ADRESAR", 28);
        FILE *out = fopen(cpm_options.outfile, "w");
        if (!out) { closedir(dir); FatalError('D', "VYSTUPNY SUBOR - CHYBA", 28); }

        struct dirent *ent;
        char path[1024];
        while ((ent = readdir(dir)) != NULL) {
            snprintf(path, sizeof(path), "%s/%s", cpm_options.infile, ent->d_name);
            struct stat sst;
            if (stat(path, &sst) != 0) continue;
            char rights[11] = "----------";
            if (S_ISDIR(sst.st_mode)) rights[0] = 'd';
            if (sst.st_mode & S_IRUSR) rights[1] = 'r';
            if (sst.st_mode & S_IWUSR) rights[2] = 'w';
            if (sst.st_mode & S_IXUSR) rights[3] = 'x';
            if (sst.st_mode & S_IRGRP) rights[4] = 'r';
            if (sst.st_mode & S_IWGRP) rights[5] = 'w';
            if (sst.st_mode & S_IXGRP) rights[6] = 'x';
            if (sst.st_mode & S_IROTH) rights[7] = 'r';
            if (sst.st_mode & S_IWOTH) rights[8] = 'w';
            if (sst.st_mode & S_IXOTH) rights[9] = 'x';

            struct tm *t = localtime(&sst.st_mtime);
            fprintf(out, "%s %ld %d %d %ld %02d-%02d-%04d %s\n",
                    rights, (long)sst.st_nlink, sst.st_uid, sst.st_gid,
                    (long)sst.st_size, t->tm_mday, t->tm_mon + 1, t->tm_year + 1900,
                    ent->d_name);
        }
        closedir(dir);
        fclose(out);
        return 0;
    }

    if (has_flag(argc,argv,"-S","--sparse")) {
        int fd_in_s = open(cpm_options.infile, O_RDONLY);
        int fd_out_s = open(cpm_options.outfile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd_in_s < 0 || fd_out_s < 0) FatalError('S', "INA CHYBA", 41);
        char sbuf[4096];
        ssize_t n;
        while ((n = read(fd_in_s, sbuf, sizeof(sbuf))) > 0) {
            int all_zero = 1;
            for (ssize_t j = 0; j < n; ++j)
                if (sbuf[j] != 0) { all_zero = 0; break; }
            if (all_zero) {
                if (lseek(fd_out_s, n, SEEK_CUR) < 0) FatalError('S',"INA CHYBA",41);
            } else {
                if (write(fd_out_s, sbuf, n) != n) FatalError('S',"INA CHYBA",41);
            }
        }
        close(fd_in_s);
        close(fd_out_s);
        struct stat st;
        if (stat(cpm_options.outfile, &st)==0) {
            if ((off_t)st.st_blocks * 512 >= st.st_size) {
                FatalError('S', "RIEDKY SUBOR NEVYTVORENY", 41);
            }
        }
        return 0;
    }

    ino_t required_inode = 0;
    if (has_flag(argc,argv,"-i","--inode")) {
        char *anum = arg_after(argc,argv,"-i","--inode");
        if (!anum) FatalError('i',"INA CHYBA",27);
        required_inode = strtoull(anum,NULL,10);
    }

    struct stat st_in;
    if (stat(cpm_options.infile, &st_in) != 0) {
        FatalError(pick_error_code(&cpm_options), "SUBOR NEEXISTUJE", base_exit_status(&cpm_options));
    }
    if (has_flag(argc,argv,"-i","--inode")) {
        if (!S_ISREG(st_in.st_mode)) {
            FatalError('i', "ZLY TYP VSTUPNEHO SUBORU", 27);
        }
        if (st_in.st_ino != required_inode) {
            FatalError('i', "ZLY INODE", 27);
        }
    }

    if (has_flag(argc,argv,"-u","--umask")) {
        char *spec = arg_after(argc,argv,"-u","--umask");
        if (!spec || apply_symbolic_umask(spec)!=0) {
            FatalError('u',"ZLA MASKA",32);
        }
    }

    off_t pos1 = 0, pos2 = 0;
    size_t num = 0;
    char x = 0;
    int lseek_mode = 0;
    if (has_flag(argc,argv,"-l","--lseek")) {
        lseek_mode = 1;
        char *arg = arg_after(argc,argv,"-l","--lseek");
        if (!arg) FatalError('l',"INA CHYBA",33);
        if (sscanf(arg, "%c,%ld,%ld,%zu", &x, &pos1, &pos2, &num) != 4) {
            FatalError('l',"INA CHYBA",33);
        }
    }

    int want_create = has_flag(argc,argv,"-c","--create");
    int want_overwrite = has_flag(argc,argv,"-o","--overwrite");
    int want_append = has_flag(argc,argv,"-a","--append");


    int fd_in = open(cpm_options.infile, O_RDONLY);
    if (fd_in < 0) FatalError(pick_error_code(&cpm_options), "SUBOR NEEXISTUJE", base_exit_status(&cpm_options));

    int fd_out = -1;
    struct stat st_out;
    int out_exists = (stat(cpm_options.outfile, &st_out) == 0);

    if (want_create) {
        if (out_exists) FatalError('c',"SUBOR EXISTUJE",23);
        char *mode_str = arg_after(argc,argv,"-c","--create");
        if (!mode_str) FatalError('c',"ZLE PRAVA",23);
        for (const char *p=mode_str; *p; ++p) if (*p<'0' || *p>'7') { FatalError('c',"ZLE PRAVA",23); }
        mode_t mode = strtol(mode_str,NULL,8) & 0777;
        fd_out = open(cpm_options.outfile, O_WRONLY|O_CREAT|O_EXCL, mode);
        if (fd_out<0) FatalError('c',"INA CHYBA",23);
    } else if (want_overwrite) {
        if (!out_exists) FatalError('o',"SUBOR NEEXISTUJE",24);
        fd_out = open(cpm_options.outfile, O_WRONLY|O_TRUNC);
        if (fd_out<0) FatalError('o',"INA CHYBA",24);
    } else if (want_append) {
        if (!out_exists) FatalError('a',"SUBOR NEEXISTUJE",22);
        fd_out = open(cpm_options.outfile, O_WRONLY|O_APPEND);
        if (fd_out<0) FatalError('a',"INA CHYBA",22);
    } else {
        if (out_exists) {
            fd_out = open(cpm_options.outfile, O_WRONLY|O_TRUNC);
        } else {
            fd_out = open(cpm_options.outfile, O_WRONLY|O_CREAT|O_TRUNC, st_in.st_mode & 0777);
        }
        if (fd_out<0) FatalError('B',"INA CHYBA",21);
    }

    ssize_t bufsize = 4096;
    if (cpm_options.fast) bufsize = 65536;
    if (cpm_options.slow) bufsize = 1;
    char *buf = (char*)malloc(bufsize);
    if (!buf) { close(fd_in); close(fd_out); FatalError('B',"INA CHYBA",21); }

    if (!lseek_mode) {
        ssize_t r;
        while ((r = read(fd_in, buf, bufsize)) > 0) {
            ssize_t w = write(fd_out, buf, r);
            if (w < 0) FatalError(pick_error_code(&cpm_options), "INA CHYBA", want_append?22:(want_overwrite?24:(want_create?23:21)));
        }
        if (r < 0) FatalError(pick_error_code(&cpm_options), "INA CHYBA", want_append?22:(want_overwrite?24:(want_create?23:21)));
    } else {
        if (lseek(fd_in, pos1, SEEK_SET) < 0)
            FatalError('l', "CHYBA POZICIE infile", 33);

        off_t lr = 0;
        if (x == 'b') lr = lseek(fd_out, pos2, SEEK_SET);
        else if (x == 'c') lr = lseek(fd_out, pos2, SEEK_CUR);
        else if (x == 'e') lr = lseek(fd_out, pos2, SEEK_END);
        else FatalError('l',"INA CHYBA",33);
        if (lr < 0) FatalError('l',"CHYBA POZICIE outfile",33);

        size_t copied = 0;
        while (copied < num) {
            size_t chunk = (num - copied) > (size_t)bufsize ? (size_t)bufsize : (num - copied);
            ssize_t r = read(fd_in, buf, chunk);
            if (r <= 0) break;
            if (write(fd_out, buf, r) != r) FatalError('l', "INA CHYBA", 33);
            copied += r;
        }
    }

    free(buf);
    if (!want_create && !want_overwrite && !want_append && !out_exists) {
        fchmod(fd_out, st_in.st_mode & 0777);
    }
    close(fd_in);
    close(fd_out);

    if (has_flag(argc,argv,"-m","--chmod")) {
        char *m = arg_after(argc,argv,"-m","--chmod");
        if (!m) FatalError('m',"ZLE PRAVA",34);
        for (const char *p=m; *p; ++p) if (*p<'0' || *p>'7') FatalError('m',"ZLE PRAVA",34);
        mode_t mode = strtol(m,NULL,8);
        if (chmod(cpm_options.outfile, mode) != 0)
            FatalError('m', "INA CHYBA", 34);
    }

    if (has_flag(argc,argv,"-t","--truncate")) {
        char *s = arg_after(argc,argv,"-t","--truncate");
        if (!s) FatalError('t',"ZAPORNA VELKOST",31);
        long long size = atoll(s);
        if (size < 0) FatalError('t',"ZAPORNA VELKOST",31);
        if (S_ISREG(st_in.st_mode)) {
            if (truncate(cpm_options.infile, (off_t)size) != 0)
                FatalError('t',"INA CHYBA",31);
        }
    }

    if (has_flag(argc,argv,"-d","--delete")) {
        struct stat st;
        if (stat(cpm_options.infile, &st) == 0 && S_ISREG(st.st_mode)) {
            if (unlink(cpm_options.infile) != 0)
                FatalError('d', "SUBOR NEBOL ZMAZANY", 26);
        }
    }

    if (0 && has_flag(argc,argv,"-D","--directory")) {
        DIR *dir = opendir(cpm_options.infile);
        if (!dir) FatalError('D', "VSTUPNY SUBOR NIE JE ADRESAR", 28);
        FILE *out = fopen(cpm_options.outfile, "w");
        if (!out) FatalError('D', "VYSTUPNY SUBOR - CHYBA", 28);

        struct dirent *ent;
        char path[1024];
        while ((ent = readdir(dir)) != NULL) {
            snprintf(path, sizeof(path), "%s/%s", cpm_options.infile, ent->d_name);
            struct stat s;
            if (stat(path, &s) != 0) continue;
            char rights[11] = "----------";
            if (S_ISDIR(s.st_mode)) rights[0] = 'd';
            if (s.st_mode & S_IRUSR) rights[1] = 'r';
            if (s.st_mode & S_IWUSR) rights[2] = 'w';
            if (s.st_mode & S_IXUSR) rights[3] = 'x';
            if (s.st_mode & S_IRGRP) rights[4] = 'r';
            if (s.st_mode & S_IWGRP) rights[5] = 'w';
            if (s.st_mode & S_IXGRP) rights[6] = 'x';
            if (s.st_mode & S_IROTH) rights[7] = 'r';
            if (s.st_mode & S_IWOTH) rights[8] = 'w';
            if (s.st_mode & S_IXOTH) rights[9] = 'x';

            struct tm *t = localtime(&s.st_mtime);
            fprintf(out, "%s %ld %d %d %ld %02d-%02d-%04d %s\n",
                    rights, (long)s.st_nlink, s.st_uid, s.st_gid,
                    (long)s.st_size, t->tm_mday, t->tm_mon + 1, t->tm_year + 1900,
                    ent->d_name);
        }
        closedir(dir);
        fclose(out);
    }

    if (0 && has_flag(argc,argv,"-S","--sparse")) {
        int fd_in_s = open(cpm_options.infile, O_RDONLY);
        int fd_out_s = open(cpm_options.outfile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd_in_s < 0 || fd_out_s < 0) FatalError('S', "INA CHYBA", 41);
        char buf[4096];
        ssize_t n;
        while ((n = read(fd_in_s, buf, sizeof(buf))) > 0) {
            int all_zero = 1;
            for (ssize_t j = 0; j < n; ++j)
                if (buf[j] != 0) { all_zero = 0; break; }
            if (all_zero) {
                if (lseek(fd_out_s, n, SEEK_CUR) < 0) FatalError('S',"INA CHYBA",41);
            } else {
                if (write(fd_out_s, buf, n) != n) FatalError('S',"INA CHYBA",41);
            }
        }
        close(fd_in_s);
        close(fd_out_s);
        struct stat st;
        if (stat(cpm_options.outfile, &st)==0) {
            if ((off_t)st.st_blocks * 512 >= st.st_size) {
                FatalError('S', "RIEDKY SUBOR NEVYTVORENY", 41);
            }
        }
    }

    return 0;
}

void FatalError(char c, const char* msg, int exit_status)
{
    int err = errno;
    const char* serr = strerror(errno);
    fprintf(stderr, "%c:%d:%s:%s\n", c, err, serr, msg);
    exit(exit_status);
}

void PrintCopymasterOptions(struct CopymasterOptions* cpm_options)
{
    if (cpm_options == 0)
        return;
    printf("infile: %s\n", cpm_options->infile);
    printf("outfile: %s\n", cpm_options->outfile);
}
