// runs the LED, vibration pulses, servo and safety shutoff in their OWN task.

void outputTick() {
  unsigned long now = millis();

  // safety: no link, or no packet for DATA_TIMEOUT_MS -> stop vibration
  // (signed compare: lastPacketTime can be a few ms newer than now)
  bool timedOut = (long)(now - lastPacketTime) > (long)DATA_TIMEOUT_MS;
  if ((not connected or timedOut) and not actuatorsShutDown) {
    shutdownActuators();
    actuatorsShutDown = true;
  }
  if (not connected) servoGoNeutral();

  updatePulses();   // vibration + servo
  updateStatusLED(LED_BLUETOOTH_PIN, connected, actuatorsShutDown,
                  reconnectAttempts < RECONNECT_ATTEMPTS_BEFORE_IDLE);
}

void outputTask(void* param) {
  for (;;) {
    outputTick();
    vTaskDelay(5 / portTICK_PERIOD_MS);   // every 5 ms
  }
}

void startOutputTask() {
  xTaskCreate(outputTask, "outputs", 4096, NULL, 2, NULL);
}
