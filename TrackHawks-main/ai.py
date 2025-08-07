import os
import numpy as np
import cv2
from sklearn.model_selection import train_test_split
from tensorflow.keras.utils import to_categorical
from tensorflow.keras.models import Sequential
from tensorflow.keras.layers import Conv2D, MaxPooling2D, Flatten, Dense,Dropout
from tensorflow.keras.callbacks import ModelCheckpoint, EarlyStopping

# Parameters
img_size = 256
data_dir = r"F:\Day2_Dataset\Day2_Dataset"  # change to your path

# Load images and labels
images = []
labels = []
class_names = sorted(os.listdir(data_dir))  # sorted to ensure consistent class order

for idx, class_name in enumerate(class_names):
    class_path = os.path.join(data_dir, class_name)
    for img_file in os.listdir(class_path):
        img_path = os.path.join(class_path, img_file)
        try:
            img = cv2.imread(img_path)
            img = cv2.resize(img, (img_size, img_size))
            images.append(img)
            labels.append(idx)
        except:
            print(f"Could not read {img_path}")
print(labels)
images = np.array(images) / 255.0  # Normalize
labels = np.array(labels)
print(labels)
# One-hot encode labels
labels = to_categorical(labels, num_classes=len(class_names))
print(labels)
# Train-test split
X_train, X_val, y_train, y_val = train_test_split(images, labels, test_size=0.2, random_state=42, stratify=labels)

# Simple CNN model
model = Sequential([
    Conv2D(8, (3, 3), activation='relu', input_shape=(img_size, img_size, 3)),
    MaxPooling2D(2, 2),
    Conv2D(16, (3, 3), activation='relu'),
    MaxPooling2D(2, 2),
    Flatten(),
    Dropout(0.2),
    Dense(32, activation='relu'),
    Dense(16, activation='relu'),
    Dense(len(class_names), activation='softmax')
])
checkpoint_cb = ModelCheckpoint(
    filepath='best_model.h5',
    monitor='val_accuracy',
    save_best_only=True,
    mode='max',
    verbose=1
)

earlystop_cb = EarlyStopping(
    monitor='val_accuracy',
    patience=5,
    mode='max',
    restore_best_weights=True,
    verbose=1
)
model.compile(optimizer='adam', loss='categorical_crossentropy', metrics=['accuracy'])
history = model.fit(X_train, y_train, epochs=15, validation_data=(X_val, y_val), batch_size=16,callbacks=[checkpoint_cb, earlystop_cb])
