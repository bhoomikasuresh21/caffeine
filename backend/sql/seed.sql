-- Seed menu for Caffeine. Runs only when the products table is empty.
-- Image paths are relative to the public/ web root.

BEGIN;

INSERT INTO products
    (id, slug, name, category, base_price, short_description, description, image,
     rating, review_count, is_featured, available_hot, available_cold, roast_level, origin)
VALUES
    (1, 'cappuccino', 'Cappuccino', 'Milk Coffee', 145,
     'Velvety steamed milk folded into a bold double shot, crowned with pillowy foam.',
     'Our Cappuccino is a study in balance: a rich double shot of Chikmagalur espresso, silky steamed milk and a generous cap of fine microfoam. Every cup is finished by hand and dusted with a whisper of cocoa for a warm, lingering finish.',
     '/assets/images/product-cappuccino.jpg', 4.8, 214, 1, 1, 0, 'Medium', 'Chikmagalur, India'),

    (2, 'americano', 'Americano', 'Black', 140,
     'Clean, bright and full-bodied - a double shot lengthened with hot water.',
     'A slower, longer way to enjoy our house espresso. Two shots are combined with gently poured hot water to open up floral and citrus notes while keeping a smooth, roasty backbone. Lovely black, or with a splash of cold milk.',
     '/assets/images/product-americano.jpg', 4.6, 168, 0, 1, 1, 'Medium-Dark', 'Coorg, India'),

    (3, 'espresso', 'Espresso', 'Espresso', 135,
     'A concentrated shot with a rich crema and a deep, cocoa-like finish.',
     'Thirty millilitres of pure focus. Our espresso is ground to order and extracted for exactly the right balance of sweetness, acidity and body. Expect a thick hazelnut crema and a long, dark-chocolate finish.',
     '/assets/images/product-espresso.jpg', 4.7, 192, 0, 1, 0, 'Dark', 'Chikmagalur, India'),

    (4, 'latte', 'Latte', 'Milk Coffee', 148,
     'Silky steamed milk and mellow espresso, finished with a delicate layer of microfoam.',
     'Creamy milk coffee with a smooth finish. Our Latte pairs a mellow double shot with plenty of softly textured milk, poured into a gentle latte-art pattern. Comforting, rounded and easy to love at any hour.',
     '/assets/images/product-latte.jpg', 4.8, 210, 1, 1, 1, 'Medium', 'Coorg, India'),

    (5, 'mocha', 'Mocha', 'Milk Coffee', 160,
     'Espresso and steamed milk married with dark cocoa and a cloud of cream.',
     'For days that call for a little indulgence. We melt 55% dark couverture cocoa into our espresso, then fold in steamed milk and top with a soft cap of cream. Rich, chocolatey and never too sweet.',
     '/assets/images/product-mocha.jpg', 4.7, 156, 0, 1, 1, 'Medium', 'Chikmagalur, India'),

    (6, 'doppio', 'Doppio', 'Doppio', 155,
     'Two ristretto-style shots pulled short for a syrupy body and concentrated sweetness.',
     'Doppio means double, and we take it seriously. Two tightly pulled shots deliver a syrupy, intensely aromatic cup with notes of dried fig and toasted almond. Served neat in a warm demitasse.',
     '/assets/images/product-doppio.jpg', 4.6, 98, 0, 1, 0, 'Dark', 'Coorg, India'),

    (7, 'cold-coffee', 'Cold Coffee', 'Cold Coffee', 170,
     'Slow-churned cold brew blended with milk and a touch of jaggery for a frothy finish.',
     'Our house Cold Coffee starts with 16-hour steeped cold brew, blended until frothy with chilled milk and a little organic jaggery. It is tall, creamy and refreshing, finished with a dusting of roasted cocoa.',
     '/assets/images/product-cold-coffee.jpg', 4.9, 248, 1, 0, 1, 'Medium', 'Bababudangiri, India'),

    (8, 'caramel-macchiato', 'Caramel Macchiato', 'Milk Coffee', 190,
     'Velvety microfoam, vanilla-kissed milk and espresso finished with burnt caramel.',
     'A layered little ceremony in a glass. Vanilla-kissed milk is topped with dense microfoam, marked with espresso and finished with our slow-cooked burnt caramel. Stir it for sweetness in every sip, or sip through the layers.',
     '/assets/images/product-caramel-macchiato.jpg', 4.9, 186, 1, 1, 1, 'Medium', 'Chikmagalur, India'),

    (9, 'flat-white', 'Flat White', 'Milk Coffee', 165,
     'Ristretto shots under a thin, glossy layer of steamed whole milk.',
     'Small, strong and precise. Two ristretto shots meet a thin veil of velvety steamed milk, creating a glossy surface and a cup that tastes of coffee first. A favourite of those who like their milk coffee bold.',
     '/assets/images/product-flat-white.jpg', 4.7, 176, 0, 1, 0, 'Medium-Dark', 'Coorg, India');

-- Sizes: Regular is the menu price; Medium adds Rs. 30 and Large adds Rs. 55.
INSERT INTO product_sizes (product_id, code, label, price, sort_order)
SELECT id, 'regular', 'Regular', base_price, 1 FROM products;
INSERT INTO product_sizes (product_id, code, label, price, sort_order)
SELECT id, 'medium', 'Medium', base_price + 30, 2 FROM products;
INSERT INTO product_sizes (product_id, code, label, price, sort_order)
SELECT id, 'large', 'Large', base_price + 55, 3 FROM products;

INSERT INTO product_tags (product_id, tag) VALUES
    (1, 'Bold'), (1, 'Creamy'), (1, 'Classic'),
    (2, 'Bold'), (2, 'Clean'), (2, 'Classic'),
    (3, 'Strong'), (3, 'Intense'), (3, 'Classic'),
    (4, 'Creamy'), (4, 'Smooth'), (4, 'Mellow'),
    (5, 'Chocolatey'), (5, 'Creamy'), (5, 'Indulgent'),
    (6, 'Strong'), (6, 'Rich'), (6, 'Pure'),
    (7, 'Chilled'), (7, 'Frothy'), (7, 'Sweet'),
    (8, 'Caramel'), (8, 'Sweet'), (8, 'Silky'),
    (9, 'Smooth'), (9, 'Bold'), (9, 'Velvety');

COMMIT;
