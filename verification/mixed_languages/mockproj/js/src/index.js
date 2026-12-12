import { formatPrice } from './util';

export function sum(items) {
  return items.reduce((acc, item) => acc + item, 0);
}

export class Cart {
  constructor() {
    this.items = [];
  }

  add(item) {
    this.items.push(item);
  }
}

const renderCart = (cart) => {
  return cart.items.map(formatPrice).join(', ');
};
