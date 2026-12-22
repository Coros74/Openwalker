package org.openwalker.app;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Build;
import android.os.IBinder;
import android.provider.Settings;

/** Keeps the hardware counter registered even with the Activity hidden. No network,
 * wake lock, GPS, or simulated steps. Explicit stop/restart establishes a new baseline. */
public final class WalkService extends Service implements SensorEventListener {
    private static final int ID = 100;
    private static final String CHANNEL = "walking";
    private static final String TRACKING_SESSION = "active_step_tracking";
    static boolean running = false;
    static String status = "Walking paused";
    private SensorManager sensors;

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && "stop".equals(intent.getAction())) {
            status = "Walking paused";
            running = false;
            getSharedPreferences(TRACKING_SESSION, MODE_PRIVATE).edit().clear().apply();
            stopSelf();
            return START_NOT_STICKY;
        }
        if (running) return START_STICKY;
        if (Build.VERSION.SDK_INT >= 29 &&
                checkSelfPermission(Manifest.permission.ACTIVITY_RECOGNITION) != PackageManager.PERMISSION_GRANTED) {
            status = "Physical activity permission required";
            stopSelf();
            return START_NOT_STICKY;
        }
        try {
            Notification notification = notification();
            if (Build.VERSION.SDK_INT >= 34)
                startForeground(ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_HEALTH);
            else startForeground(ID, notification);
        } catch (RuntimeException e) {
            status = "Could not start background walking";
            stopSelf();
            return START_NOT_STICKY;
        }
        int wireless=WifiWalkActivity.state(this);
        if(wireless!=WifiWalkActivity.IDLE&&wireless!=WifiWalkActivity.ACTIVE&&wireless!=WifiWalkActivity.REGISTERED){
            status="Wireless transfer pending";stopSelf();return START_NOT_STICKY;
        }
        try{
            LocalWalkJournal journal=new LocalWalkJournal(this);
            if(journal.walking())journal.activateMarker();
            if(journal.phase().equals("complete")){
                // A completed local receipt can coexist with a current
                // wireless walk. Clear only the old local active marker.
                if(!NativeWalker.finishLocalWalk(journal.id()))
                    throw new java.io.IOException("Another linked walk is active.");
                journal.clearMarker();
            }
            RegisteredReturnJournal.recoverLocal(this);
            if(RegisteredReturnJournal.localPending(this)||
                !WalkLifecycle.canTrack(journal.phase(),wireless,RegisteredReturnJournal.localRegistration(this)!=null)){
                status="Local transfer pending or finished";stopSelf();return START_NOT_STICKY;
            }
        }catch(Exception e){status="Local walk unavailable";stopSelf();return START_NOT_STICKY;}
        String error = NativeWalker.refreshRemoteWalk()?NativeWalker.init(getFilesDir().getAbsolutePath()):"Wireless state unavailable";
        if (error != null || !NativeWalker.activeWalk() || !prepareCounter(intent == null)) {
            status = "Profile unavailable";
            stopSelf();
            return START_NOT_STICKY;
        }
        sensors = getSystemService(SensorManager.class);
        Sensor counter = sensors == null ? null : sensors.getDefaultSensor(Sensor.TYPE_STEP_COUNTER);
        if (counter == null) {
            status = "No hardware step counter";
            stopSelf();
            return START_NOT_STICKY;
        }
        try {
            running = sensors.registerListener(this, counter, SensorManager.SENSOR_DELAY_NORMAL);
        } catch (SecurityException e) {
            running = false;
        }
        status = running ? "Waiting for step sensor…" : "Step sensor unavailable";
        if (!running) {
            stopSelf();
            return START_NOT_STICKY;
        }
        return START_STICKY;
    }

    private boolean prepareCounter(boolean systemRestart) {
        String profile = NativeWalker.trackingProfile();
        if (profile == null) return false;
        int boot = -1;
        try { boot = Settings.Global.getInt(getContentResolver(), Settings.Global.BOOT_COUNT, -1); }
        catch (RuntimeException ignored) { /* Unknown boot: start a fresh baseline. */ }
        SharedPreferences prefs = getSharedPreferences(TRACKING_SESSION, MODE_PRIVATE);
        if (StepTrackingRestart.keepBaseline(systemRestart, boot, prefs.getInt("boot", -1),
                profile, prefs.getString("profile", null))) return true;
        if (!NativeWalker.resetCounter()) return false;
        // Save the restart guard before registering so a newly saved baseline
        // can never be mistaken for a counter from a different boot/profile.
        prefs.edit().putInt("boot", boot).putString("profile", profile).commit();
        return true;
    }

    private Notification notification() {
        NotificationManager manager = getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel(CHANNEL, "Walking", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0,
                new Intent(this, WalkerActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        PendingIntent stop = PendingIntent.getService(this, 1,
                new Intent(this, WalkService.class).setAction("stop"),
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Builder(this, CHANNEL)
                .setSmallIcon(R.drawable.ic_walker_notification)
                .setContentTitle("OpenWalker")
                .setContentText("Walking • recording hardware steps")
                .setContentIntent(open).setOngoing(true).setOnlyAlertOnce(true)
                .addAction(new Notification.Action.Builder(null, "Stop", stop).build())
                .build();
    }

    @Override public void onSensorChanged(SensorEvent event) {
        if (!running || event.sensor.getType() != Sensor.TYPE_STEP_COUNTER || event.values.length == 0) return;
        float total = event.values[0];
        if (!Float.isFinite(total) || total < 0) return;
        if (!NativeWalker.sample((long)total)) {
            status = "Unable to save profile; walking stopped";
            stopSelf();
        } else {
            status = "Walking • hardware counter active";
        }
    }
    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) {}

    @Override public void onDestroy() {
        if (sensors != null) sensors.unregisterListener(this);
        if (running) {
            NativeWalker.save();
            if (status.startsWith("Walking")) status = "Walking paused";
        }
        running = false;
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
}
