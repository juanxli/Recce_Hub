package com.reccehud.bridge.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Binder
import android.os.Build
import android.os.IBinder
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import com.reccehud.bridge.MainActivity
import com.reccehud.bridge.ble.BleLinkState
import com.reccehud.bridge.ble.HudBleClient
import com.reccehud.bridge.ble.HudBridgeUiState
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch

/**
 * Bound + foreground service keeping BLE 0xFF10 telemetry & co-driver audio alive
 * reliably when the companion UI is backgrounded or the phone screen locks.
 */
class HudBridgeService : Service() {
  companion object {
    const val CHANNEL_ID = "recce_hud_bridge"
    const val NOTIFICATION_ID = 1001
    const val ACTION_ENSURE_FOREGROUND = "com.reccehud.bridge.action.ENSURE_FOREGROUND"
    const val ACTION_DISCONNECT = "com.reccehud.bridge.action.DISCONNECT"
  }

  inner class LocalBinder : Binder() {
    fun getService(): HudBridgeService = this@HudBridgeService
  }

  private val binder = LocalBinder()
  private val serviceScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)

  lateinit var bleClient: HudBleClient
    private set

  private var hasBoundClients = false
  private var isForeground = false
  private var lastNotifState: BleLinkState? = null
  private var lastNotifName: String = ""

  override fun onCreate() {
    super.onCreate()
    createNotificationChannel()
    bleClient = HudBleClient(applicationContext)

    serviceScope.launch {
      bleClient.state.collectLatest { st ->
        when (st.linkState) {
          BleLinkState.CONNECTING, BleLinkState.LINKED, BleLinkState.RECONNECTING -> {
            promoteForeground(st)
          }
          BleLinkState.DISCONNECTED, BleLinkState.SCANNING -> {
            if (isForeground) {
              ServiceCompat.stopForeground(this@HudBridgeService, ServiceCompat.STOP_FOREGROUND_REMOVE)
              isForeground = false
              lastNotifState = null
            }
            if (!hasBoundClients && st.linkState == BleLinkState.DISCONNECTED) {
              stopSelf()
            }
          }
        }
      }
    }
  }

  override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
    when (intent?.action) {
      ACTION_DISCONNECT -> {
        bleClient.disconnect()
        if (isForeground) {
          ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
          isForeground = false
          lastNotifState = null
        }
        if (!hasBoundClients) stopSelf()
      }
      ACTION_ENSURE_FOREGROUND -> {
        promoteForeground(bleClient.state.value)
      }
    }
    return START_NOT_STICKY
  }

  override fun onBind(intent: Intent?): IBinder {
    hasBoundClients = true
    return binder
  }

  override fun onRebind(intent: Intent?) {
    hasBoundClients = true
  }

  override fun onUnbind(intent: Intent?): Boolean {
    hasBoundClients = false
    val st = bleClient.state.value.linkState
    if (st == BleLinkState.DISCONNECTED) {
      stopSelf()
    }
    return true
  }

  override fun onDestroy() {
    serviceScope.cancel()
    if (isForeground) {
      ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
      isForeground = false
    }
    bleClient.release()
    super.onDestroy()
  }

  private fun promoteForeground(st: HudBridgeUiState) {
    val devName = st.connectedName.ifEmpty { st.savedName.ifEmpty { "T4S3_HUD" } }
    if (isForeground && lastNotifState == st.linkState && lastNotifName == devName) {
      return
    }
    val notification = buildNotification(st.linkState, devName)
    val fgType = foregroundServiceTypes()
    try {
      ServiceCompat.startForeground(this, NOTIFICATION_ID, notification, fgType)
    } catch (_: SecurityException) {
      val fallbackType = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
        ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
      } else {
        0
      }
      ServiceCompat.startForeground(this, NOTIFICATION_ID, notification, fallbackType)
    }
    isForeground = true
    lastNotifState = st.linkState
    lastNotifName = devName
  }

  private fun foregroundServiceTypes(): Int {
    return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
      ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE or
        ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
    } else {
      0
    }
  }

  private fun buildNotification(linkState: BleLinkState, devName: String): Notification {
    val contentText = when (linkState) {
      BleLinkState.LINKED -> "Linked to $devName (0xFF10)"
      BleLinkState.CONNECTING -> "Connecting to $devName..."
      BleLinkState.RECONNECTING -> "Reconnecting to $devName (out of range)..."
      BleLinkState.SCANNING -> "Scanning for T4S3_HUD..."
      BleLinkState.DISCONNECTED -> "Preparing RECCE HUD bridge..."
    }
    val openIntent = PendingIntent.getActivity(
      this,
      0,
      Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
      PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
    )
    val disconnectIntent = PendingIntent.getService(
      this,
      1,
      Intent(this, HudBridgeService::class.java).setAction(ACTION_DISCONNECT),
      PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
    )
    return NotificationCompat.Builder(this, CHANNEL_ID)
      .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
      .setContentTitle("RECCE HUD Co-Driver Bridge")
      .setContentText(contentText)
      .setOngoing(true)
      .setOnlyAlertOnce(true)
      .setContentIntent(openIntent)
      .addAction(0, "Disconnect", disconnectIntent)
      .build()
  }

  private fun createNotificationChannel() {
    val mgr = getSystemService(NotificationManager::class.java) ?: return
    val channel = NotificationChannel(
      CHANNEL_ID,
      "RECCE HUD Co-Driver Bridge",
      NotificationManager.IMPORTANCE_LOW,
    ).apply {
      description = "Keeps 0xFF10 telemetry & spoken pacenote audio active"
      setShowBadge(false)
    }
    mgr.createNotificationChannel(channel)
  }
}
