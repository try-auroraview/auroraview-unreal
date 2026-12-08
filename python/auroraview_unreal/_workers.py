"""Bounded callback execution independent of the Unreal transport."""

import logging
import queue
import threading
import time

_LOG = logging.getLogger(__name__)


class CallbackWorkers:
    """Fixed worker count and bounded waiting queue, including event callbacks."""

    def __init__(self, count, capacity, name):
        self._queue = queue.Queue(maxsize=capacity)
        self._stopped = threading.Event()
        self.threads = [threading.Thread(target=self._run, name=name + "-worker-" + str(i), daemon=True)
                        for i in range(count)]
        for thread in self.threads:
            thread.start()

    def submit(self, function):
        if self._stopped.is_set():
            return False
        try:
            self._queue.put_nowait(function)
            return True
        except queue.Full:
            return False

    def _run(self):
        while not self._stopped.is_set():
            try:
                function = self._queue.get(timeout=0.05)
            except queue.Empty:
                continue
            try:
                if not self._stopped.is_set():
                    function()
            except BaseException:
                # Script exits belong to that callback, not to the worker pool.
                _LOG.exception("AuroraView Python callback failed")
            finally:
                self._queue.task_done()

    def stop(self):
        self._stopped.set()
        while True:
            try:
                self._queue.get_nowait()
                self._queue.task_done()
            except queue.Empty:
                break

    def join(self, deadline):
        current = threading.current_thread()
        for thread in self.threads:
            if thread is not current:
                thread.join(max(0, deadline - time.monotonic()))
        return [thread.name for thread in self.threads if thread is not current and thread.is_alive()]


