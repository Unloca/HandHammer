package com.example;

import java.util.List;

public class OrderService {
    private int count;

    public int total(List<Integer> values) {
        int sum = 0;
        for (Integer value : values) {
            sum += value;
        }
        return sum;
    }

    public void reset() {
        count = 0;
    }
}
