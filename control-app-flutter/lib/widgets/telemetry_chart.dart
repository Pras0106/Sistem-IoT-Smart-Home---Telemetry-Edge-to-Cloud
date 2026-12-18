import 'dart:math' as math;
import 'package:flutter/material.dart';

class ChartSeries {
  final String label;
  final Color color;
  final List<double> values;

  const ChartSeries({
    required this.label,
    required this.color,
    required this.values,
  });
}

class TelemetryLineChart extends StatelessWidget {
  final String title;
  final String unit;
  final List<ChartSeries> series;
  final double? thresholdValue;

  const TelemetryLineChart({
    super.key,
    required this.title,
    required this.unit,
    required this.series,
    this.thresholdValue,
  });

  @override
  Widget build(BuildContext context) {
    return Card(
      color: const Color(0xFF161B22),
      shape: RoundedRectangleBorder(
        borderRadius: BorderRadius.circular(12),
        side: const BorderSide(color: Color(0xFF30363D)),
      ),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              mainAxisAlignment: MainAxisAlignment.spaceBetween,
              children: [
                Text(
                  title,
                  style: const TextStyle(
                    fontSize: 15,
                    fontWeight: FontWeight.w600,
                    color: Colors.white,
                  ),
                ),
                Wrap(
                  spacing: 12,
                  children: series.map((s) {
                    final latest =
                        s.values.isNotEmpty ? s.values.last.toStringAsFixed(1) : '--';
                    return Row(
                      mainAxisSize: MainAxisSize.min,
                      children: [
                        Container(
                          width: 10,
                          height: 10,
                          decoration: BoxDecoration(
                            color: s.color,
                            shape: BoxShape.circle,
                          ),
                        ),
                        const SizedBox(width: 4),
                        Text(
                          '${s.label}: $latest$unit',
                          style: const TextStyle(fontSize: 12, color: Colors.white70),
                        ),
                      ],
                    );
                  }).toList(),
                ),
              ],
            ),
            const SizedBox(height: 14),
            SizedBox(
              height: 180,
              width: double.infinity,
              child: CustomPaint(
                painter: _LineChartPainter(
                  series: series,
                  unit: unit,
                  thresholdValue: thresholdValue,
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _LineChartPainter extends CustomPainter {
  final List<ChartSeries> series;
  final String unit;
  final double? thresholdValue;

  _LineChartPainter({
    required this.series,
    required this.unit,
    this.thresholdValue,
  });

  @override
  void paint(Canvas canvas, Size size) {
    final allValues = series.expand((s) => s.values).toList();
    double minVal = allValues.isEmpty ? 0 : allValues.reduce(math.min);
    double maxVal = allValues.isEmpty ? 100 : allValues.reduce(math.max);
    if (thresholdValue != null && allValues.isNotEmpty) {
      maxVal = math.max(maxVal, thresholdValue!);
    }
    if ((maxVal - minVal).abs() < 1.0) {
      minVal -= 5;
      maxVal += 5;
    } else {
      final pad = (maxVal - minVal) * 0.12;
      minVal = math.max(0, minVal - pad);
      maxVal += pad;
    }

    const leftPad = 42.0;
    const bottomPad = 12.0;
    final chartW = size.width - leftPad;
    final chartH = size.height - bottomPad;

    final gridPaint = Paint()
      ..color = const Color(0xFF21262D)
      ..strokeWidth = 1;

    final textPainter = TextPainter(textDirection: TextDirection.ltr);

    for (int i = 0; i <= 4; i++) {
      final y = chartH * (i / 4.0);
      canvas.drawLine(Offset(leftPad, y), Offset(size.width, y), gridPaint);

      final labelVal = maxVal - (maxVal - minVal) * (i / 4.0);
      textPainter.text = TextSpan(
        text: '${labelVal.toStringAsFixed(0)}$unit',
        style: const TextStyle(color: Colors.white38, fontSize: 10),
      );
      textPainter.layout();
      textPainter.paint(canvas, Offset(0, y - 6));
    }

    if (thresholdValue != null &&
        thresholdValue! >= minVal &&
        thresholdValue! <= maxVal) {
      final ty = chartH * (1 - (thresholdValue! - minVal) / (maxVal - minVal));
      final threshPaint = Paint()
        ..color = Colors.redAccent.withOpacity(0.5)
        ..strokeWidth = 1.2;
      canvas.drawLine(Offset(leftPad, ty), Offset(size.width, ty), threshPaint);
    }

    for (final s in series) {
      if (s.values.length < 2) continue;
      final path = Path();
      final count = s.values.length;
      for (int i = 0; i < count; i++) {
        final x = leftPad + (chartW * i / (count - 1));
        final normY = (s.values[i] - minVal) / (maxVal - minVal);
        final y = chartH * (1 - normY.clamp(0.0, 1.0));
        if (i == 0) {
          path.moveTo(x, y);
        } else {
          path.lineTo(x, y);
        }
      }
      final linePaint = Paint()
        ..color = s.color
        ..strokeWidth = 2.2
        ..style = PaintingStyle.stroke;
      canvas.drawPath(path, linePaint);
    }
  }

  @override
  bool shouldRepaint(covariant _LineChartPainter oldDelegate) => true;
}
