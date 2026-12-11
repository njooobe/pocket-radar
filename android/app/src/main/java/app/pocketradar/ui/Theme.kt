package app.pocketradar.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ColorScheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

// The Pocket Radar's own colours, the same on every phone: a radar screen at
// night. Green is the normal state (connected, on, chosen), amber what waits or
// warns (and the route alerts), red only errors and what deletes.

private val DarkColors = darkColorScheme(
    primary = Color(0xFF3DDC84),
    onPrimary = Color(0xFF00210F),
    primaryContainer = Color(0xFF113726),
    onPrimaryContainer = Color(0xFFB6F5CF),
    secondary = Color(0xFFFFB300),
    onSecondary = Color(0xFF2A1A00),
    secondaryContainer = Color(0xFF3B2B06),
    onSecondaryContainer = Color(0xFFFFDEA0),
    tertiary = Color(0xFF6FC8FF),
    onTertiary = Color(0xFF00243A),
    error = Color(0xFFFF5C5C),
    onError = Color(0xFF2D0000),
    errorContainer = Color(0xFF4A1616),
    onErrorContainer = Color(0xFFFFDAD6),
    background = Color(0xFF0B1117),
    onBackground = Color(0xFFE3EAF0),
    surface = Color(0xFF0B1117),
    onSurface = Color(0xFFE3EAF0),
    surfaceVariant = Color(0xFF1A252F),
    onSurfaceVariant = Color(0xFF8FA1B0),
    surfaceTint = Color(0xFF0B1117),  // no tint: the surfaces are told apart by their own colours and borders
    outline = Color(0xFF3A4A57),
    outlineVariant = Color(0xFF1F2C37),
    inverseSurface = Color(0xFFE3EAF0),
    inverseOnSurface = Color(0xFF0B1117),
    inversePrimary = Color(0xFF1B7F4B),
    surfaceContainerLowest = Color(0xFF070B0F),
    surfaceContainerLow = Color(0xFF0F171E),
    surfaceContainer = Color(0xFF121B23),
    surfaceContainerHigh = Color(0xFF17222C),
    surfaceContainerHighest = Color(0xFF1D2934),
    surfaceBright = Color(0xFF22303C),
    surfaceDim = Color(0xFF0B1117),
)

// The same accents, darker, to be read on a light background.
private val LightColors = lightColorScheme(
    primary = Color(0xFF1B7F4B),
    onPrimary = Color(0xFFFFFFFF),
    primaryContainer = Color(0xFFC9EFD8),
    onPrimaryContainer = Color(0xFF00391E),
    secondary = Color(0xFFA36800),
    onSecondary = Color(0xFFFFFFFF),
    secondaryContainer = Color(0xFFFFE2AE),
    onSecondaryContainer = Color(0xFF3A2500),
    tertiary = Color(0xFF00658F),
    onTertiary = Color(0xFFFFFFFF),
    error = Color(0xFFC62828),
    onError = Color(0xFFFFFFFF),
    errorContainer = Color(0xFFFFDAD6),
    onErrorContainer = Color(0xFF410002),
    background = Color(0xFFF3F6F8),
    onBackground = Color(0xFF0E1720),
    surface = Color(0xFFF3F6F8),
    onSurface = Color(0xFF0E1720),
    surfaceVariant = Color(0xFFE2E8ED),
    onSurfaceVariant = Color(0xFF4E5F6D),
    surfaceTint = Color(0xFFF3F6F8),
    outline = Color(0xFF9AA8B3),
    outlineVariant = Color(0xFFD5DDE3),
    inverseSurface = Color(0xFF16202A),
    inverseOnSurface = Color(0xFFE3EAF0),
    inversePrimary = Color(0xFF3DDC84),
    surfaceContainerLowest = Color(0xFFFFFFFF),
    surfaceContainerLow = Color(0xFFF8FAFB),
    surfaceContainer = Color(0xFFFFFFFF),
    surfaceContainerHigh = Color(0xFFFFFFFF),
    surfaceContainerHighest = Color(0xFFE8EDF1),
    surfaceBright = Color(0xFFFFFFFF),
    surfaceDim = Color(0xFFDCE3E8),
)

/** What waits or warns: amber. */
val ColorScheme.warning: Color get() = secondary
val ColorScheme.warningContainer: Color get() = secondaryContainer

private val Base = Typography()

private val RadarTypography = Base.copy(
    headlineMedium = Base.headlineMedium.copy(fontWeight = FontWeight.SemiBold),
    headlineSmall = Base.headlineSmall.copy(fontWeight = FontWeight.SemiBold),
    titleLarge = Base.titleLarge.copy(fontWeight = FontWeight.SemiBold),
    titleMedium = Base.titleMedium.copy(fontWeight = FontWeight.SemiBold),
    labelLarge = Base.labelLarge.copy(fontWeight = FontWeight.SemiBold),
)

/** Numbers and technical data (versions, sizes, coordinates, percentages): monospace. */
object DataText {
    val medium: TextStyle = Base.bodyMedium.copy(fontFamily = FontFamily.Monospace, fontSize = 13.sp)
    val small: TextStyle = Base.bodySmall.copy(fontFamily = FontFamily.Monospace)
}

private val RadarShapes = Shapes(
    extraSmall = RoundedCornerShape(6.dp),
    small = RoundedCornerShape(10.dp),
    medium = RoundedCornerShape(12.dp),
    large = RoundedCornerShape(16.dp),
    extraLarge = RoundedCornerShape(24.dp),
)

/** The cards: rounded, with a thin border instead of a shadow. */
val CardShape = RoundedCornerShape(16.dp)

/** Dark as the system is dark (the radar's own look), light when the system is. */
@Composable
fun RadarTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = if (isSystemInDarkTheme()) DarkColors else LightColors,
        typography = RadarTypography,
        shapes = RadarShapes,
        content = content,
    )
}
