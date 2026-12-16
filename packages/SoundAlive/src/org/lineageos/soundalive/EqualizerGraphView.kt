/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.util.AttributeSet
import android.util.TypedValue
import android.view.MotionEvent
import android.view.View
import kotlin.math.abs
import kotlin.math.roundToInt

class EqualizerGraphView
@JvmOverloads
constructor(
    context: Context,
    attrs: AttributeSet? = null,
    defStyleAttr: Int = 0,
) : View(context, attrs, defStyleAttr) {

    var onBandChangedListener: ((band: Int, levelDb: Int) -> Unit)? = null

    private val levels = IntArray(SoundAliveCore.NUM_BANDS)
    private var activeBand = -1
    private var graphEnabled = true

    private val accentColor = resolveThemeColor(android.R.attr.colorAccent, Color.BLUE)
    private val primaryTextColor = resolveThemeColor(android.R.attr.textColorPrimary, Color.BLACK)
    private val secondaryTextColor =
        resolveThemeColor(android.R.attr.textColorSecondary, Color.GRAY)

    private val gridPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeWidth = dp(1f)
            color = withAlpha(secondaryTextColor, 46)
        }

    private val zeroLinePaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeWidth = dp(1.25f)
            color = withAlpha(secondaryTextColor, 82)
        }

    private val trackPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeWidth = dp(4f)
            strokeCap = Paint.Cap.ROUND
            color = withAlpha(secondaryTextColor, 64)
        }

    private val activeTrackPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeWidth = dp(4.5f)
            strokeCap = Paint.Cap.ROUND
        }

    private val thumbPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.FILL
        }

    private val thumbHaloPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.FILL
        }

    private val axisLabelPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            textAlign = Paint.Align.RIGHT
            textSize = sp(11f)
            color = secondaryTextColor
        }

    private val freqLabelPaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            textAlign = Paint.Align.CENTER
            textSize = sp(11f)
            color = secondaryTextColor
        }

    private val valueBadgePaint =
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            textAlign = Paint.Align.CENTER
            textSize = sp(11f)
            isFakeBoldText = true
            color = primaryTextColor
        }

    private var plotLeft = 0f
    private var plotRight = 0f
    private var plotTop = 0f
    private var plotBottom = 0f

    fun setBandLevels(values: IntArray) {
        for (i in 0 until SoundAliveCore.NUM_BANDS) {
            levels[i] =
                if (i < values.size) {
                    values[i].coerceIn(
                        SoundAliveCore.MIN_BAND_LEVEL_DB,
                        SoundAliveCore.MAX_BAND_LEVEL_DB,
                    )
                } else {
                    0
                }
        }
        invalidate()
    }

    fun getBandLevels(): IntArray = levels.copyOf()

    fun setGraphEnabled(enabled: Boolean) {
        graphEnabled = enabled
        isEnabled = enabled
        if (!enabled) {
            activeBand = -1
        }
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val w = width.toFloat()
        val h = height.toFloat()
        if (w <= 0f || h <= 0f) return

        val leftAxisWidth = dp(42f)
        plotLeft = leftAxisWidth + dp(8f)
        plotRight = w - dp(12f)
        plotTop = dp(24f)
        plotBottom = h - dp(30f)
        val plotHeight = (plotBottom - plotTop).coerceAtLeast(1f)
        val plotWidth = (plotRight - plotLeft).coerceAtLeast(1f)

        // Draw horizontal gridlines (-10 to +10 in 2.5 dB intervals = 8 intervals)
        val gridSteps = 8
        for (step in 0..gridSteps) {
            val y = plotTop + (plotHeight * step / gridSteps.toFloat())
            val paint = if (step == gridSteps / 2) zeroLinePaint else gridPaint
            canvas.drawLine(plotLeft, y, plotRight, y, paint)
        }

        // Left dB axis labels: 10dB, 0dB, -10dB
        val labelX = leftAxisWidth
        val textOffsetY = (axisLabelPaint.descent() + axisLabelPaint.ascent()) / 2f
        canvas.drawText("10dB", labelX, plotTop - textOffsetY, axisLabelPaint)
        canvas.drawText("0dB", labelX, plotTop + plotHeight / 2f - textOffsetY, axisLabelPaint)
        canvas.drawText("-10dB", labelX, plotBottom - textOffsetY, axisLabelPaint)

        val effectiveAccent = if (graphEnabled) accentColor else withAlpha(secondaryTextColor, 128)
        activeTrackPaint.color = effectiveAccent
        thumbPaint.color = effectiveAccent
        thumbHaloPaint.color = withAlpha(effectiveAccent, 44)
        freqLabelPaint.color =
            if (graphEnabled) secondaryTextColor else withAlpha(secondaryTextColor, 110)

        val count = SoundAliveCore.NUM_BANDS
        val thumbRadius = dp(9.5f)
        val activeThumbRadius = dp(11.5f)
        val minDb = SoundAliveCore.MIN_BAND_LEVEL_DB.toFloat()
        val spanDb = (SoundAliveCore.MAX_BAND_LEVEL_DB - SoundAliveCore.MIN_BAND_LEVEL_DB).toFloat()
        val freqY = h - dp(8f)

        for (i in 0 until count) {
            val x = bandCenterX(i, plotLeft, plotWidth)
            val norm = ((levels[i] - minDb) / spanDb).coerceIn(0f, 1f)
            val thumbY = plotBottom - norm * plotHeight

            // Full background track
            canvas.drawLine(x, plotTop, x, plotBottom, trackPaint)
            // Filled track from bottom (-10dB) up to thumb, matching OneUI Equalizer
            canvas.drawLine(x, plotBottom, x, thumbY, activeTrackPaint)

            // Thumb circle (with subtle halo when dragged)
            if (i == activeBand && graphEnabled) {
                canvas.drawCircle(x, thumbY, activeThumbRadius + dp(5f), thumbHaloPaint)
                canvas.drawCircle(x, thumbY, activeThumbRadius, thumbPaint)
                val sign = if (levels[i] > 0) "+" else ""
                canvas.drawText("${sign}${levels[i]} dB", x, dp(14f), valueBadgePaint)
            } else {
                canvas.drawCircle(x, thumbY, thumbRadius, thumbPaint)
            }

            canvas.drawText(FREQ_LABELS[i], x, freqY, freqLabelPaint)
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (!graphEnabled) return false
        val plotWidth = (plotRight - plotLeft).coerceAtLeast(1f)

        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                parent?.requestDisallowInterceptTouchEvent(true)
                activeBand = findNearestBand(event.x, plotLeft, plotWidth)
                updateBandFromY(activeBand, event.y)
                invalidate()
                return true
            }
            MotionEvent.ACTION_MOVE -> {
                if (activeBand in 0 until SoundAliveCore.NUM_BANDS) {
                    updateBandFromY(activeBand, event.y)
                    invalidate()
                }
                return true
            }
            MotionEvent.ACTION_UP,
            MotionEvent.ACTION_CANCEL -> {
                activeBand = -1
                parent?.requestDisallowInterceptTouchEvent(false)
                invalidate()
                return true
            }
        }
        return super.onTouchEvent(event)
    }

    private fun bandCenterX(index: Int, left: Float, width: Float): Float {
        val margin = width / (SoundAliveCore.NUM_BANDS * 2f)
        val usable = (width - margin * 2f).coerceAtLeast(1f)
        return left + margin + usable * index / (SoundAliveCore.NUM_BANDS - 1).toFloat()
    }

    private fun findNearestBand(x: Float, left: Float, width: Float): Int {
        var best = 0
        var bestDist = Float.MAX_VALUE
        for (i in 0 until SoundAliveCore.NUM_BANDS) {
            val dist = abs(x - bandCenterX(i, left, width))
            if (dist < bestDist) {
                bestDist = dist
                best = i
            }
        }
        return best
    }

    private fun updateBandFromY(band: Int, y: Float) {
        if (band !in 0 until SoundAliveCore.NUM_BANDS) return
        val plotHeight = (plotBottom - plotTop).coerceAtLeast(1f)
        val norm = ((plotBottom - y) / plotHeight).coerceIn(0f, 1f)
        val span = SoundAliveCore.MAX_BAND_LEVEL_DB - SoundAliveCore.MIN_BAND_LEVEL_DB
        val db = (SoundAliveCore.MIN_BAND_LEVEL_DB + norm * span).roundToInt()
            .coerceIn(SoundAliveCore.MIN_BAND_LEVEL_DB, SoundAliveCore.MAX_BAND_LEVEL_DB)
        if (levels[band] != db) {
            levels[band] = db
            onBandChangedListener?.invoke(band, db)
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

    private fun dp(value: Float): Float =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics)

    private fun sp(value: Float): Float =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, value, resources.displayMetrics)

    companion object {
        private val FREQ_LABELS = arrayOf("63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k")
    }
}
