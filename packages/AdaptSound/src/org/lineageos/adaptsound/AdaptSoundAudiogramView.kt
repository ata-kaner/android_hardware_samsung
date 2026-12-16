/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.adaptsound

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.util.AttributeSet
import android.util.TypedValue
import android.view.View

/**
 * Dual-ear 12-bar vertical audiogram matching OneUI's Adapt Sound visualization,
 * themed with Material You dynamic colors.
 */
class AdaptSoundAudiogramView
@JvmOverloads
constructor(
    context: Context,
    attrs: AttributeSet? = null,
    defStyleAttr: Int = 0,
) : View(context, attrs, defStyleAttr) {

    private val leftBands = IntArray(AdaptSoundCore.BANDS_PER_EAR) { AdaptSoundCore.MIN_GAIN }
    private val rightBands = IntArray(AdaptSoundCore.BANDS_PER_EAR) { AdaptSoundCore.MIN_GAIN }
    private var showEnabledBoost = true
    private var alwaysShowEnabledLegend = false

    private val accentColor = resolveThemeColor(android.R.attr.colorAccent, Color.BLUE)
    private val surfaceColor = resolveThemeColor(android.R.attr.colorBackground, Color.WHITE)
    private val secondaryTextColor =
        resolveThemeColor(android.R.attr.textColorSecondary, Color.GRAY)

    private val borderPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeWidth = dp(1f)
            color = withAlpha(secondaryTextColor, 54)
        }

    private val trackPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.FILL
            color = withAlpha(secondaryTextColor, 44)
        }

    private val enabledBarPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.FILL
            color = accentColor
        }

    // Opaque tint blended against the theme surface so drawing it on top of
    // enabledBarPaint produces two distinct stacked segments (enabled vs disabled)
    // in both light and dark themes.
    private val disabledBarPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.FILL
            color = blendOpaque(accentColor, surfaceColor, 0.44f)
        }

    private val headerPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            textAlign = Paint.Align.CENTER
            textSize = sp(13f)
            color = secondaryTextColor
        }

    private val tierLabelPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            textAlign = Paint.Align.CENTER
            textSize = sp(11f)
            color = secondaryTextColor
        }

    private val axisPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            textSize = sp(10.5f)
            color = secondaryTextColor
        }

    private val legendPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            textAlign = Paint.Align.LEFT
            textSize = sp(11.5f)
            color = secondaryTextColor
        }

    private val rect = RectF()

    fun setGains(allTwelveGains: IntArray, showBoost: Boolean = showEnabledBoost) {
        for (i in 0 until AdaptSoundCore.BANDS_PER_EAR) {
            leftBands[i] =
                if (i < allTwelveGains.size) {
                    AdaptSoundCore.sanitizeGain(allTwelveGains[i])
                } else {
                    AdaptSoundCore.MIN_GAIN
                }
            val rIdx = i + AdaptSoundCore.BANDS_PER_EAR
            rightBands[i] =
                if (rIdx < allTwelveGains.size) {
                    AdaptSoundCore.sanitizeGain(allTwelveGains[rIdx])
                } else {
                    AdaptSoundCore.MIN_GAIN
                }
        }
        showEnabledBoost = showBoost
        invalidate()
    }

    fun setShowEnabledBoost(showBoost: Boolean) {
        if (showEnabledBoost != showBoost) {
            showEnabledBoost = showBoost
            invalidate()
        }
    }

    fun setAlwaysShowEnabledLegend(alwaysShow: Boolean) {
        if (alwaysShowEnabledLegend != alwaysShow) {
            alwaysShowEnabledLegend = alwaysShow
            invalidate()
        }
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val w = width.toFloat()
        val h = height.toFloat()
        if (w <= 0f || h <= 0f) return

        val padH = dp(8f)
        val headerHeight = dp(24f)
        val axisHeight = dp(20f)
        val legendRowHeight = dp(18f)
        val showEnabledLegend = showEnabledBoost || alwaysShowEnabledLegend
        val legendBlockHeight = if (showEnabledLegend) dp(42f) else dp(24f)

        val boxLeft = padH
        val boxRight = w - padH
        val boxTop = headerHeight
        val boxBottom = (h - axisHeight - legendBlockHeight).coerceAtLeast(boxTop + dp(80f))
        val boxWidth = (boxRight - boxLeft).coerceAtLeast(1f)
        val boxHeight = (boxBottom - boxTop).coerceAtLeast(1f)

        val centerWidth = dp(64f).coerceAtMost(boxWidth * 0.24f)
        val earAreaWidth = ((boxWidth - centerWidth) / 2f).coerceAtLeast(1f)
        val leftEarStart = boxLeft
        val leftEarEnd = boxLeft + earAreaWidth
        val rightEarStart = boxRight - earAreaWidth
        val rightEarEnd = boxRight

        val headerY = boxTop - dp(8f)
        canvas.drawText(
            context.getString(R.string.adapt_sound_graph_left),
            (leftEarStart + leftEarEnd) / 2f,
            headerY,
            headerPaint,
        )
        canvas.drawText(
            context.getString(R.string.adapt_sound_graph_right),
            (rightEarStart + rightEarEnd) / 2f,
            headerY,
            headerPaint,
        )

        canvas.drawRect(boxLeft, boxTop, boxRight, boxBottom, borderPaint)
        val tier1Y = boxTop + boxHeight / 3f
        val tier2Y = boxTop + (boxHeight * 2f) / 3f
        canvas.drawLine(boxLeft, tier1Y, boxRight, tier1Y, borderPaint)
        canvas.drawLine(boxLeft, tier2Y, boxRight, tier2Y, borderPaint)

        val centerX = (boxLeft + boxRight) / 2f
        val tierTextOffset = (tierLabelPaint.descent() + tierLabelPaint.ascent()) / 2f
        canvas.drawText(
            context.getString(R.string.adapt_sound_tier_excellent),
            centerX,
            (boxTop + tier1Y) / 2f - tierTextOffset,
            tierLabelPaint,
        )
        canvas.drawText(
            context.getString(R.string.adapt_sound_tier_good),
            centerX,
            (tier1Y + tier2Y) / 2f - tierTextOffset,
            tierLabelPaint,
        )

        val barTop = boxTop + dp(8f)
        val barBottom = boxBottom - dp(8f)
        drawEarBars(canvas, leftBands, leftEarStart + dp(6f), leftEarEnd - dp(4f), barTop, barBottom)
        drawEarBars(
            canvas,
            rightBands,
            rightEarStart + dp(4f),
            rightEarEnd - dp(6f),
            barTop,
            barBottom,
        )

        val axisY = boxBottom + dp(14f)
        val lowLabel = context.getString(R.string.adapt_sound_low_tones)
        val highLabel = context.getString(R.string.adapt_sound_high_tones)

        axisPaint.textAlign = Paint.Align.LEFT
        canvas.drawText(lowLabel, leftEarStart + dp(6f), axisY, axisPaint)
        canvas.drawText(lowLabel, rightEarStart + dp(4f), axisY, axisPaint)
        axisPaint.textAlign = Paint.Align.RIGHT
        canvas.drawText(highLabel, leftEarEnd - dp(4f), axisY, axisPaint)
        canvas.drawText(highLabel, rightEarEnd - dp(6f), axisY, axisPaint)

        val swatchW = dp(18f)
        val swatchH = dp(6f)
        val swatchR = swatchH / 2f
        val textX = boxLeft + swatchW + dp(10f)
        val legendTextOffset = (legendPaint.descent() + legendPaint.ascent()) / 2f
        var rowCenterY = boxBottom + axisHeight + dp(12f)

        if (showEnabledLegend) {
            rect.set(boxLeft, rowCenterY - swatchR, boxLeft + swatchW, rowCenterY + swatchR)
            canvas.drawRoundRect(rect, swatchR, swatchR, enabledBarPaint)
            canvas.drawText(
                context.getString(R.string.adapt_sound_legend_enabled),
                textX,
                rowCenterY - legendTextOffset,
                legendPaint,
            )
            rowCenterY += legendRowHeight
        }

        rect.set(boxLeft, rowCenterY - swatchR, boxLeft + swatchW, rowCenterY + swatchR)
        canvas.drawRoundRect(rect, swatchR, swatchR, disabledBarPaint)
        canvas.drawText(
            context.getString(R.string.adapt_sound_legend_disabled),
            textX,
            rowCenterY - legendTextOffset,
            legendPaint,
        )
    }

    private fun drawEarBars(
        canvas: Canvas,
        sixBands: IntArray,
        areaLeft: Float,
        areaRight: Float,
        barTop: Float,
        barBottom: Float,
    ) {
        val barCount = BARS_PER_EAR
        val totalWidth = (areaRight - areaLeft).coerceAtLeast(1f)
        val barHeight = (barBottom - barTop).coerceAtLeast(1f)
        val step = totalWidth / barCount
        val barWidth = (step * 0.56f).coerceIn(dp(3f), dp(8f))
        val cornerR = barWidth / 2f

        for (i in 0 until barCount) {
            val gain = interpolatedGain(sixBands, i)
            val cx = areaLeft + step * (i + 0.5f)
            val left = cx - barWidth / 2f
            val right = cx + barWidth / 2f

            rect.set(left, barTop, right, barBottom)
            canvas.drawRoundRect(rect, cornerR, cornerR, trackPaint)

            val lossFraction =
                ((gain - AdaptSoundCore.MIN_GAIN) /
                        (AdaptSoundCore.MAX_GAIN - AdaptSoundCore.MIN_GAIN).toFloat())
                    .coerceIn(0f, 1f)
            val disabledFrac = (0.82f - lossFraction * 0.54f).coerceIn(0.24f, 0.84f)

            if (showEnabledBoost) {
                val boostDelta = 0.08f + lossFraction * 0.42f
                val enabledFrac = (disabledFrac + boostDelta).coerceIn(disabledFrac, 0.90f)
                val enabledTop = barBottom - enabledFrac * barHeight
                rect.set(left, enabledTop, right, barBottom)
                canvas.drawRoundRect(rect, cornerR, cornerR, enabledBarPaint)
            }

            val disabledTop = barBottom - disabledFrac * barHeight
            rect.set(left, disabledTop, right, barBottom)
            canvas.drawRoundRect(rect, cornerR, cornerR, disabledBarPaint)
        }
    }

    private fun interpolatedGain(sixBands: IntArray, barIndex: Int): Float {
        val base = barIndex / 2
        return if (barIndex % 2 == 0 || base + 1 >= sixBands.size) {
            sixBands[base.coerceAtMost(sixBands.size - 1)].toFloat()
        } else {
            (sixBands[base] + sixBands[base + 1]) / 2f
        }
    }

    private fun resolveThemeColor(attrRes: Int, fallback: Int): Int {
        val tv = TypedValue()
        return if (context.theme.resolveAttribute(attrRes, tv, true)) {
            if (tv.resourceId != 0) context.getColor(tv.resourceId) else tv.data
        } else {
            fallback
        }
    }

    private fun withAlpha(color: Int, alpha: Int): Int =
        Color.argb(alpha.coerceIn(0, 255), Color.red(color), Color.green(color), Color.blue(color))

    private fun blendOpaque(fg: Int, bg: Int, fgRatio: Float): Int {
        val ratio = fgRatio.coerceIn(0f, 1f)
        val inv = 1f - ratio
        val r = (Color.red(fg) * ratio + Color.red(bg) * inv).toInt().coerceIn(0, 255)
        val g = (Color.green(fg) * ratio + Color.green(bg) * inv).toInt().coerceIn(0, 255)
        val b = (Color.blue(fg) * ratio + Color.blue(bg) * inv).toInt().coerceIn(0, 255)
        return Color.rgb(r, g, b)
    }

    private fun dp(value: Float): Float =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics)

    private fun sp(value: Float): Float =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, value, resources.displayMetrics)

    companion object {
        private const val BARS_PER_EAR = 12
    }
}
