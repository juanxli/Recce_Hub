package com.reccehud.bridge.ui.track

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.reccehud.bridge.ui.theme.HudAmber
import com.reccehud.bridge.ui.theme.HudBorder
import com.reccehud.bridge.ui.theme.HudEmerald
import com.reccehud.bridge.ui.theme.HudMuted
import com.reccehud.bridge.ui.theme.HudPanel
import com.reccehud.bridge.ui.theme.HudText
import java.util.Locale

@Composable
internal fun CreateTrackDialog(
  createStageDefault: Boolean,
  onDismiss: () -> Unit,
  onConfirm: (rawName: String, isOpenStage: Boolean) -> Unit,
) {
  var newName by remember { mutableStateOf("") }
  var isOpenStage by remember(createStageDefault) { mutableStateOf(createStageDefault) }

  AlertDialog(
    onDismissRequest = onDismiss,
    containerColor = HudPanel,
    title = {
      Text(
        text = if (isOpenStage) "New Custom Stage (Start + Finish)" else "New Custom Circuit Track (S/F)",
        color = HudText,
        fontWeight = FontWeight.Bold,
        fontSize = 16.sp,
      )
    },
    text = {
      Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        OutlinedTextField(
          value = newName,
          onValueChange = { newName = it.take(20).uppercase(Locale.US) },
          placeholder = { Text(if (isOpenStage) "E.G. COLLSEROLA STAGE" else "E.G. KARTING CLUB", color = HudMuted) },
          singleLine = true,
          colors = OutlinedTextFieldDefaults.colors(
            focusedBorderColor = HudEmerald,
            unfocusedBorderColor = HudBorder,
            focusedTextColor = HudText,
            unfocusedTextColor = HudText,
          ),
        )
        Row(
          modifier = Modifier.fillMaxWidth(),
          horizontalArrangement = Arrangement.SpaceBetween,
          verticalAlignment = Alignment.CenterVertically,
        ) {
          Text(
            text = if (isOpenStage) "Point-to-Point Stage (Start + Finish)" else "Closed Track (S/F Loop)",
            color = HudText,
            fontSize = 12.5.sp,
          )
          Switch(
            checked = isOpenStage,
            onCheckedChange = { isOpenStage = it },
            colors = SwitchDefaults.colors(checkedThumbColor = HudText, checkedTrackColor = HudAmber),
          )
        }
      }
    },
    confirmButton = {
      Button(
        onClick = { onConfirm(newName, isOpenStage) },
        colors = ButtonDefaults.buttonColors(containerColor = HudEmerald, contentColor = Color(0xFF05130E)),
      ) { Text("CREATE & DROP", fontWeight = FontWeight.Bold) }
    },
    dismissButton = {
      TextButton(onClick = onDismiss) {
        Text("CANCEL", color = HudMuted)
      }
    },
  )
}
