static const char*ops[]={"merge","pages","rotate","compress","render","text","images-pdf","png","jpeg","rotate-image","flip","office","csv-json","json-csv","format-json","extract","ocr","mp3","wav",NULL};
static const char*exts[]={"pdf","pdf","pdf","pdf","png","txt","pdf","png","jpg","png","png","pdf","json","csv","json","files","txt","mp3","wav"};
static void convert_run(W*w,Shell*s){
 W*b=gtk_widget_get_parent(w),*pick=NEXT(CHILD(b)),*list=NEXT(pick),*arg=NEXT(list),*out=NEXT(arg);
 guint i=gtk_drop_down_get_selected(GTK_DROP_DOWN(pick));
 const char*op=ops[i];if(!*TXT(out))return;
 g_autoptr(GPtrArray)paths=g_ptr_array_new();
 for(W*r=CHILD(list);r;r=NEXT(r))if(gtk_check_button_get_active(GTK_CHECK_BUTTON(r)))g_ptr_array_add(paths,g_object_get_data(G_OBJECT(r),"p"));
 if(!paths->len)return;
 if(i==0||i==6){g_ptr_array_add(paths,NULL);job(s,NULL,op,TXT(out),(char**)paths->pdata,NULL);}
 else for(guint j=0;j<paths->len;j++){
 char*p=paths->pdata[j];S(name)=g_path_get_basename(p);S(dest)=paths->len>1?F("%s/%s.prism.%s",TXT(out),name,exts[i]):g_strdup(TXT(out));
 job(s,NULL,op,dest,(char*[]){p,*TXT(arg)&&((i>=1&&i<=2)||i==4||i==7)?(char*)TXT(arg):NULL,NULL},NULL);}
 dismiss(b);}
static void convert(Shell*s){
 W*b=dialog(s,"Conversion Studio",510,320);APP(b,cl(label("Export a new file"),"section"));
 const char*names[]={"Merge PDFs in tab order","Extract / reorder PDF pages","Rotate PDF page 90°","Compress PDF • lossless","PDF page → PNG","PDF → text","Images → PDF in tab order","PNG / resize to fit","JPEG","Rotate image → PNG","Flip horizontally → PNG","Office → PDF","CSV → JSON","JSON records → CSV","Format & validate JSON","Extract archive to new folder","OCR → text","Audio → MP3","Audio → WAV",NULL};
 W*pick=gtk_drop_down_new_from_strings(names);APP(b,pick);W*list=box(1,3);APP(b,list);
 GtkNotebook*n=GTK_NOTEBOOK(s->tabs);Doc*d=current(s);
 for(int i=0;i<gtk_notebook_get_n_pages(n);i++){
 Doc*t=g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(n,i)),"doc");
 if(!g_file_test(t->path,G_FILE_TEST_IS_REGULAR))continue;
 S(name)=g_path_get_basename(t->path);W*c=gtk_check_button_new_with_label(name);gtk_check_button_set_active(GTK_CHECK_BUTTON(c),t==d);
 g_object_set_data_full(G_OBJECT(c),"p",g_strdup(t->path),g_free);APP(list,c);}
 if(!CHILD(list)){dismiss(b);msg(s,"Open source files first");choose(s);return;}
 gtk_drop_down_set_selected(GTK_DROP_DOWN(pick),EQ(d->kind,"Image")?6:EQ(d->kind,"Office")?11:EQ(d->kind,"Archive")?15:EQ(d->kind,"Media")?17:EQ(d->kind,"Text")?14:0);
 APP(b,entry("Page (1), order (3,1-2), or max PNG size (px)"));
 APP(b,entry("Absolute output path • existing folder for batches"));
 APP(b,cl(label("Uses saved files. Existing outputs are never replaced."),"dim-label"));
 cl(btn(b,NULL,"Export",convert_run,s),"suggested-action");}
