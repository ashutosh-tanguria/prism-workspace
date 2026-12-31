// Use directory handles for descent. Never recurse through a symlink, copy a
// special file or publish a partially populated tree.
#include <dirent.h>

static gboolean copy_error(GError **error,int code) {
    g_set_error_literal(error,G_IO_ERROR,g_io_error_from_errno(code),g_strerror(code));
    return FALSE;
}
static gboolean copy_bytes(int from,int to,const struct stat *before,GError **error) {
    char buf[32768];
    off_t total=0;
    while (total<before->st_size) {
        ssize_t n=read(from,buf,MIN((off_t)sizeof buf,before->st_size-total));
        if (n<0 && errno==EINTR) continue;
        if (n<=0) return copy_error(error,n<0?errno:EIO);
        for (ssize_t i=0;i<n;) {
            ssize_t m=write(to,buf+i,n-i);
            if (m<0 && errno==EINTR) continue;
            if (m<=0) return copy_error(error,m<0?errno:EIO);
            i+=m;
        }
        total+=n;
    }
    struct stat after;
    if (fstat(from,&after) || fsync(to)) return copy_error(error,errno);
    if (before->st_size!=after.st_size || before->st_mtim.tv_sec!=after.st_mtim.tv_sec ||
        before->st_mtim.tv_nsec!=after.st_mtim.tv_nsec) return copy_error(error,EBUSY);
    return TRUE;
}
// Consumes src. dst stays open for the caller.
static gboolean copy_children(int src,int dst,const struct stat *stage,int depth,GError **error) {
    DIR *dir=fdopendir(src);
    if (!dir) { int code=errno; close(src); return copy_error(error,code); }
    gboolean ok=TRUE;
    while (ok) {
        errno=0;
        struct dirent *entry=readdir(dir);
        if (!entry) { if (errno) ok=copy_error(error,errno); break; }
        const char *name=entry->d_name;
        if (EQ(name,".") || EQ(name,"..")) continue;
        struct stat st;
        if (fstatat(src,name,&st,AT_SYMLINK_NOFOLLOW)) { ok=copy_error(error,errno); break; }
        gboolean folder=S_ISDIR(st.st_mode);
        if ((!folder && !S_ISREG(st.st_mode)) || depth>=64 ||
            (st.st_dev==stage->st_dev && st.st_ino==stage->st_ino)) {
            g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_NOT_SUPPORTED,
                "Cannot copy links, special files, deep trees or a folder into itself");
            ok=FALSE;
            break;
        }
        int in=openat(src,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC|(folder?O_DIRECTORY:0));
        if (in<0) {ok=copy_error(error,errno); break;}
        struct stat actual;
        if (fstat(in,&actual) || actual.st_dev!=st.st_dev || actual.st_ino!=st.st_ino) {
            close(in); ok=copy_error(error,EBUSY); break;
        }
        if (folder && mkdirat(dst,name,0700)) {
            int code=errno; close(in); ok=copy_error(error,code); break;
        }
        int out=openat(dst,name,O_CLOEXEC|O_NOFOLLOW|(folder?O_RDONLY|O_DIRECTORY:O_CREAT|O_WRONLY|O_EXCL),0600);
        if (out<0) { int code=errno; close(in); ok=copy_error(error,code); break; }
        if (folder) ok=copy_children(in,out,stage,depth+1,error);
        else {
            ok=copy_bytes(in,out,&actual,error);
            close(in);
        }
        if (close(out) && ok) ok=copy_error(error,errno);
    }
    closedir(dir);
    return ok;
}
static void discard_staged_tree(int fd) {
    DIR *dir=fdopendir(fd);
    if (!dir) { close(fd); return; }
    struct dirent *item;
    while ((item=readdir(dir))) {
        const char *name=item->d_name;
        if (EQ(name,".") || EQ(name,"..")) continue;
        int sub=openat(fd,name,O_RDONLY|O_NOFOLLOW|O_DIRECTORY|O_CLOEXEC);
        if (sub>=0) { discard_staged_tree(sub); unlinkat(fd,name,AT_REMOVEDIR); }
        else unlinkat(fd,name,0);
    }
    closedir(dir);
}
static gboolean copy_folder(const char *path,const char *dest,GError **error) {
    g_autofree char *src=realpath(path,NULL), *parent=realpath(dest,NULL);
    if (!src || !parent) return copy_error(error,errno);
    S(prefix)=F("%s/",src);
    if (EQ(src,"/") || EQ(src,parent) || g_str_has_prefix(parent,prefix))
        return copy_error(error,EINVAL);
    S(name)=g_path_get_basename(path);
    S(target)=g_build_filename(parent,name,NULL);
    if (g_file_test(target,G_FILE_TEST_EXISTS)) return copy_error(error,EEXIST);
    S(tmp)=g_build_filename(parent,".prism-copy-XXXXXX",NULL);
    if (!g_mkdtemp(tmp)) return copy_error(error,errno);
    int out=open(tmp,O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    struct stat stage;
    gboolean ok=FALSE;
    if (out<0 || fstat(out,&stage)) copy_error(error,errno);
    else {
        int in=open(path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if (in<0) copy_error(error,errno);
        else if (copy_children(in,out,&stage,0,error)) {
            if (renameat2(AT_FDCWD,tmp,AT_FDCWD,target,RENAME_NOREPLACE)) copy_error(error,errno);
            else ok=TRUE;
        }
    }
    if (ok) close(out);
    else {
        if (out>=0) discard_staged_tree(out);
        g_rmdir(tmp);
    }
    return ok;
}
