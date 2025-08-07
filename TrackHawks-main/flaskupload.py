from flask import Flask, request, Response
import tensorflow as tf
import numpy as np

app = Flask(__name__)

interpreter = tf.lite.Interpreter(model_path=r"E:\new py projects\bosch\float16model.tflite")
interpreter.allocate_tensors()
input_details = interpreter.get_input_details()
output_details = interpreter.get_output_details()

@app.route('/upload', methods=['POST'])  # Must match ESP32's uploadURL
def process():
    # Verify that the POST content is an image/jpeg.
    content_type = request.headers.get("Content-Type", "")
    if "image/jpeg" not in content_type:
        return Response("Invalid Content-Type", status=400, mimetype="text/plain")

    # Read the raw image data
    image_data = request.get_data()


    img_normalized = image_data.astype(np.float32) / 255.0

    input_data = np.expand_dims(img_normalized, axis=0)

    interpreter.set_tensor(input_details[0]['index'], input_data)
    interpreter.invoke()
    output_data = interpreter.get_tensor(output_details[0]['index'])
    predicted_label = np.argmax(output_data)
    confidence = np.max(output_data)
    if predicted_label == 4:
        command = "violation"
    elif predicted_label == 1:
        command = "greenzebra"
    elif predicted_label == 3:
        command= "redzebra"
    else:
        command = "stop"

    # Return the command as plain text.
    return Response(command, status=200, mimetype="text/plain")


if __name__ == '__main__':
    # Run the Flask app on all IP addresses on port 5000.
    app.run(host="0.0.0.0", port=5000)