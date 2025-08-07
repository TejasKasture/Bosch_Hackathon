import time
import numpy as np
import tensorflow as tf
import cv2 as cv

# Path to image
path = r"E:\new py projects\bosch\received.jpg" # Replace this with the image path
interpreter = tf.lite.Interpreter(model_path="float16model.tflite")
interpreter.allocate_tensors()

# Get input and output details
input_details = interpreter.get_input_details()
output_details = interpreter.get_output_details()
# Start timing
start = time.time()
# Load and preprocess the image
img = cv.imread(path)
#img = cv.cvtColor(img, cv.COLOR_BGR2RGB)
img = cv.resize(img, (256,256))
# Normalize if needed (assuming model was trained on normalized inputs)
img_normalized = img.astype(np.float32) / 255.0

# Add batch dimension
input_data = np.expand_dims(img_normalized, axis=0)

# Set input tensor
interpreter.set_tensor(input_details[0]['index'], input_data)
# Run inference
interpreter.invoke()
output_data = interpreter.get_tensor(output_details[0]['index'])
predicted_label = np.argmax(output_data)
confidence = np.max(output_data)

print(f"✅ Predicted Label: {predicted_label} with confidence: {confidence:.2f}")
print(f"⏱️ Inference Time: {time.time() - start:.4f} seconds")
