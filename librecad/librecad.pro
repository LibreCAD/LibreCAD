TEMPLATE = subdirs
TARGET = librecad

# Compile the shared sources once. Stage the worker before the GUI bundle.
SUBDIRS = src offset_worker app
offset_worker.depends = src
app.depends = offset_worker
