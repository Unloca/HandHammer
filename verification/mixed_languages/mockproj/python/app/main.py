from models import Order


def build_order(order_id):
    order = Order(order_id)
    return order


class OrderApp:
    def run(self):
        return build_order(1)
