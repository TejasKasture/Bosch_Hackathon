from flask import Flask, request

app = Flask(__name__)


@app.route('/upload', methods=['POST'])  # Must match ESP32's uploadURL
def handle_upload():
    if not request.data:
        return "No data received", 400

    # Save the received image
    with open("received.jpg", "wb") as f:
        f.write(request.data)

    return "Image saved", 200


if __name__ == '__main__':
    app.run(host='0.0.0.0', port=5000)  # Verify port matches