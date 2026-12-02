#!/usr/bin/env python3
"""Exercise production preference IO against an in-memory SD fault model."""
import os
from pathlib import Path
import re
import subprocess
import tempfile


def run():
    root = Path(__file__).resolve().parents[1]
    source = (root / "src/pet_chip_reader.c").read_text()

    def function(name):
        match = re.search(r"static (?:void|bool) " + name + r"\([^;]*?\) \{", source)
        assert match, name
        start = source.index("{", match.start())
        depth, end = 1, start + 1
        while depth:
            depth += (source[end] == "{") - (source[end] == "}")
            end += 1
        return source[match.start():end]

    harness = r'''
#include "pet_core.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PET_DIR "pet"
#define PET_LEARNING_FILE "current"
#define PET_LEARNING_BACKUP "backup"
#define PET_LEARNING_TEMP "temp"
enum {FSAM_READ,FSAM_WRITE,FSOM_OPEN_EXISTING,FSOM_CREATE_ALWAYS};
typedef struct { bool exists; size_t size; uint8_t data[PET_LEARNING_STORE_MAX+1]; } Blob;
typedef struct { Blob files[3]; bool unavailable,fail_write,fail_sync,fail_close,fail_rename; unsigned writes; } Disk;
typedef struct { Disk* storage; PetLearning learning; bool learning_locked; char status[80]; } PetApp;
typedef struct { Disk* disk; unsigned index; bool open; } File;
typedef struct { PetApp* app; const char* paths[3]; } StoragePaths;
static unsigned index_of(const char* path) { return !strcmp(path,"current") ? 0 : !strcmp(path,"backup") ? 1 : 2; }
static bool exists(PetApp* app,const char* path) { return app->storage->files[index_of(path)].exists; }
static bool file_exists(void* ctx,PetFile f) { StoragePaths* p=ctx; return exists(p->app,p->paths[f]); }
static bool file_remove(void* ctx,PetFile f) { StoragePaths* p=ctx; p->app->storage->files[index_of(p->paths[f])].exists=false; return true; }
static bool file_rename(void* ctx,PetFile a,PetFile b) {
    StoragePaths* p=ctx; Disk* d=p->app->storage; if(d->fail_rename) return false;
    unsigned i=index_of(p->paths[a]),j=index_of(p->paths[b]);
    d->files[j]=d->files[i]; d->files[i].exists=false; return true;
}
static const PetStorageOps storage_ops={file_exists,file_remove,file_rename};
static File* storage_file_alloc(Disk* d) { File* f=calloc(1,sizeof(*f)); assert(f); f->disk=d; return f; }
static bool storage_file_open(File* f,const char* path,int access,int mode) {
    (void)mode; if(f->disk->unavailable) return false; f->index=index_of(path);
    Blob* b=&f->disk->files[f->index]; if(access==FSAM_READ && !b->exists) return false;
    if(access==FSAM_WRITE) { b->exists=true; b->size=0; }
    f->open=true; return true;
}
static size_t storage_file_size(File* f) { return f->disk->files[f->index].size; }
static size_t storage_file_read(File* f,void* out,size_t size) { memcpy(out,f->disk->files[f->index].data,size); return size; }
static size_t storage_file_write(File* f,const void* data,size_t size) {
    ++f->disk->writes; if(f->disk->fail_write) return 0;
    Blob* b=&f->disk->files[f->index]; assert(size<=sizeof(b->data)); memcpy(b->data,data,size); b->size=size; return size;
}
static bool storage_file_sync(File* f) { return !f->disk->fail_sync; }
static bool storage_file_is_open(File* f) { return f->open; }
static bool storage_file_close(File* f) { f->open=false; return !f->disk->fail_close; }
static void storage_file_free(File* f) { free(f); }
static void storage_common_mkdir(Disk* d,const char* path) { (void)d; (void)path; }
'''
    tests = r'''
int main(void) {
    Disk disk={0}; PetApp app={.storage=&disk}; load_learning(&app);
    assert(!app.learning_locked && pet_learning_preferred(&app.learning)==0);
    uint8_t raw[PET_RAW_SIZE]={0};
    assert(pet_learning_record(&app.learning,raw,1,134200,1234,0,"mntm-012"));
    assert(save_learning(&app) && disk.writes==1);
    Blob saved=disk.files[0]; memset(&app.learning,0,sizeof(app.learning)); load_learning(&app);
    assert(app.learning.count==1 && pet_learning_preferred(&app.learning)==1);
    assert(app.learning.records[0].time_to_detection_ms==1234);
    assert(!strcmp(app.learning.records[0].firmware,"mntm-012"));
    disk.files[1]=saved; disk.files[0].exists=false; load_learning(&app);
    assert(app.learning.count==1); /* Valid backup only when primary is absent. */
    disk.files[0]=saved; disk.files[0].data[0]^=1; Blob corrupt=disk.files[0];
    load_learning(&app); assert(app.learning_locked && app.learning.count==0);
    assert(!save_learning(&app) && !memcmp(&corrupt,&disk.files[0],sizeof(corrupt)));
    assert(pet_learning_preferred(&app.learning)==0); /* Never substitutes backup for corrupt primary. */
    app.learning_locked=false; pet_learning_init(&app.learning); /* Explicit confirmed reset. */
    assert(save_learning(&app)); load_learning(&app); assert(!app.learning.count);
    for(unsigned failure=0;failure<5;++failure) {
        disk=(Disk){0}; disk.files[0]=saved; app=(PetApp){.storage=&disk}; load_learning(&app);
        assert(pet_learning_record(&app.learning,raw,0,125000,1500,0,"test"));
        if(failure==0) disk.unavailable=true;
        if(failure==1) disk.fail_write=true;
        if(failure==2) disk.fail_sync=true;
        if(failure==3) disk.fail_close=true;
        if(failure==4) disk.fail_rename=true;
        assert(!save_learning(&app)); assert(!memcmp(&saved,&disk.files[0],sizeof(saved)));
    }
    disk=(Disk){0}; disk.files[0].exists=true; disk.files[0].size=PET_LEARNING_STORE_MAX+1;
    app=(PetApp){.storage=&disk}; load_learning(&app); assert(app.learning_locked && !app.learning.count);
    puts("learning IO: cold/missing/corrupt/oversize/backup/reset/write-sync-close-rename failures passed");
}
'''
    with tempfile.TemporaryDirectory(prefix="pet-learning-io-") as directory:
        path = Path(directory)
        (path / "io.c").write_text(harness + function("load_learning") + function("save_learning") + tests)
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g",
                        "-I", str(root / "src"), str(root / "src/pet_core.c"),
                        str(path / "io.c"), "-o", str(path / "io")], check=True)
        subprocess.run([str(path / "io")], check=True)


if __name__ == "__main__":
    run()
