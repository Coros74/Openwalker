package org.openwalker.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.view.View;
import android.widget.*;

public final class BackupActivity extends Activity {
    private static final int EXPORT=83;
    private LocalBackupStore backups;
    private String selected;
    private boolean exporting;
    private int dp(int n){return Math.round(n*getResources().getDisplayMetrics().density);}
    @Override public void onCreate(Bundle state){
        super.onCreate(state);backups=new LocalBackupStore(getFilesDir());
        if(state!=null)selected=state.getString("selected");
        setTitle("Save backups");
        LinearLayout layout=new LinearLayout(this);layout.setOrientation(LinearLayout.VERTICAL);
        int padding=dp(16);layout.setPadding(padding,padding,padding,padding);
        TextView title=new TextView(this);title.setText("Save backups");title.setTextSize(23);layout.addView(title);
        TextView note=new TextView(this);note.setText("OpenWalker backs up the game save automatically before each transfer. Tap a backup to export a verified copy to a location of your choice. App-private backups are removed if the app is uninstalled.");note.setTextSize(14);
        layout.addView(note);
        ListView list=new ListView(this);
        String[] names=backups.list();
        String[] labels=new String[names.length];
        for(int i=0;i<names.length;i++)labels[i]=label(names[i]);
        list.setAdapter(new ArrayAdapter<>(this,android.R.layout.simple_list_item_1,labels));
        list.setOnItemClickListener((parent,view,position,id)->chooseExport(names[position]));
        if(names.length==0){
            TextView empty=new TextView(this);empty.setText("No automatic backups yet.");empty.setTextSize(16);layout.addView(empty);
        }
        layout.addView(list,new LinearLayout.LayoutParams(-1,0,1));
        Button close=new Button(this);close.setText("Back");close.setOnClickListener(v->{if(!exporting)finish();});layout.addView(close);
        layout.setOnApplyWindowInsetsListener((v,insets)->{
            if(android.os.Build.VERSION.SDK_INT>=30){
                android.graphics.Insets bars=insets.getInsets(android.view.WindowInsets.Type.systemBars()|android.view.WindowInsets.Type.displayCutout());
                v.setPadding(padding+bars.left,padding+bars.top,padding+bars.right,padding+bars.bottom);
            }return insets;
        });
        setContentView(layout);layout.requestApplyInsets();
    }
    private String label(String name){
        try{
            int offset=name.indexOf('-',7)+1;
            String stamp=name.substring(offset,offset+18);
            java.text.SimpleDateFormat input=new java.text.SimpleDateFormat("yyyyMMdd-HHmmssSSS",java.util.Locale.ROOT);
            String date=java.text.DateFormat.getDateTimeInstance(java.text.DateFormat.MEDIUM,java.text.DateFormat.SHORT)
                .format(input.parse(stamp));
            return (name.startsWith("before-stroll-")?"Before stroll":"Before return")+" · "+date;
        }catch(Exception ignored){return name;}
    }
    private void chooseExport(String name){
        if(exporting)return;
        selected=name;
        Intent file=new Intent(Intent.ACTION_CREATE_DOCUMENT);file.addCategory(Intent.CATEGORY_OPENABLE);
        file.setType("application/octet-stream");file.putExtra(Intent.EXTRA_TITLE,"OpenWalker-"+name);
        file.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        startActivityForResult(file,EXPORT);
    }
    @Override protected void onSaveInstanceState(Bundle state){super.onSaveInstanceState(state);state.putString("selected",selected);}
    @Override protected void onActivityResult(int request,int result,Intent data){
        super.onActivityResult(request,result,data);
        if(request!=EXPORT||result!=RESULT_OK||selected==null||data==null||data.getData()==null||exporting)return;
        final String name=selected;final Uri uri=data.getData();exporting=true;
        new Thread(()->{
            try{
                byte[] snapshot=backups.read(name);
                new LocalSaveFile(getContentResolver(),uri).exportBackup(snapshot);
                runOnUiThread(()->finishExport("Backup exported","The separate copy was verified."));
            }catch(Exception e){runOnUiThread(()->finishExport("Backup not exported",e.getMessage()==null?"Unable to verify the export.":e.getMessage()));}
        },"export-save-backup").start();
    }
    private void finishExport(String title,String message){
        exporting=false;
        if(!isFinishing()&&!isDestroyed())new AlertDialog.Builder(this).setTitle(title).setMessage(message).setPositiveButton("OK",null).show();
    }
}
