import tensorflow as tf

# Load the .h5 model
model = tf.keras.models.load_model("best_model.h5")

# Convert the model
converter = tf.lite.TFLiteConverter.from_keras_model(model)
converter.optimizations = [tf.lite.Optimize.DEFAULT]
converter.target_spec.supported_types = [tf.float16]
tflite_model = converter.convert()

# Save the .tflite model
with open("float16model.tflite", "wb") as f:
    f.write(tflite_model)

print("✅ Converted to model.tflite")
