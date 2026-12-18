import 'package:flutter_test/flutter_test.dart';
import 'package:control_app_flutter/main.dart';

void main() {
  testWidgets('SmartHomeApp renders dashboard title', (WidgetTester tester) async {
    await tester.pumpWidget(const SmartHomeApp());
    expect(find.text('Smart Home Edge-to-Cloud Telemetry'), findsOneWidget);
  });
}
