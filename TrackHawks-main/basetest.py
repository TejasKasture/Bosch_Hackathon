import time
import numpy as np
import tensorflow as tf
import cv2 as cv
from tensorflow.keras.models import load_model


model = load_model('best_model.h5')
# Path to image
path = r"F:\Day2_Dataset\Day2_Dataset\red_zebra\captured_20250402_125402.jpg"  # Replace this with the image path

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

output_data=model.predict(input_data)
# Get predicted label
predicted_label = np.argmax(output_data)
confidence = np.max(output_data)

print(f"✅ Predicted Label: {predicted_label} with confidence: {confidence:.2f}")
print(f"⏱️ Inference Time: {time.time() - start:.4f} seconds")
